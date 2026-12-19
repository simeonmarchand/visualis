#include "library/backup.h"
#include "library/library.h"
#include "media/mediafiles.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

#include <memory>

using visualis::Library;

// Tests restoring a library from a backup folder made by backUpLibrary (#351). tst_backup tests
// making the backups.
namespace {

const QDateTime kSunday(QDate(2026, 12, 13), QTime(9, 0), QTimeZone::UTC);

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString hashOf(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool exec(Library &library, const QString &sql)
{
    QSqlQuery q(library.database());
    return q.exec(sql);
}

// A library in its own folder, as it would be on one Mac.
struct TestLibrary {
    QTemporaryDir dir;
    QString folder = dir.filePath("Visualis");
    std::unique_ptr<Library> library;

    explicit TestLibrary(const std::vector<visualis::Migration> &migrations = Library::migrations())
        : library(Library::open(folder, migrations).library)
    {
    }

    bool addSong(const QString &title)
    {
        return exec(*library, QStringLiteral("INSERT INTO song (id, title, created_at, updated_at) VALUES ('%1', '%2', '', '')")
                                  .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), title));
    }
    bool addService(const QString &title)
    {
        return exec(*library, QStringLiteral("INSERT INTO service (id, title, created_at, updated_at) VALUES ('%1', '%2', '', '')")
                                  .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), title));
    }
    // Adds `bytes` as a media file with its media_asset row, and returns its path relative to
    // media/.
    QString addMedia(const QByteArray &bytes)
    {
        const QString hash = hashOf(bytes);
        const QString file = visualis::mediaFileFor(hash, QStringLiteral("mp4"));
        if (!writeFile(library->mediaPath() + u'/' + file, bytes))
            return {};
        const bool saved = exec(*library, QStringLiteral("INSERT INTO media_asset (id, content_hash, file, kind, created_at) "
                                                         "VALUES ('%1', '%2', '%3', 'video', '')")
                                              .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), hash, file));
        return saved ? file : QString();
    }
    visualis::BackupResult backUp(const QString &backupFolder, const QDateTime &when, const QString &id,
                                  bool beforeRestore = false) const
    {
        visualis::BackupSource source{library->databasePath(), library->mediaPath(), id};
        source.beforeRestore = beforeRestore;
        return visualis::backUpLibrary(source, backupFolder, 10, when);
    }
};

// The current schema plus one step: a library made by a newer Visualis.
std::vector<visualis::Migration> newerSchema()
{
    std::vector<visualis::Migration> migrations = Library::migrations();
    migrations.push_back({Library::latestVersion() + 1, {QStringLiteral("CREATE TABLE from_the_future (x)")}});
    return migrations;
}

// The first `version` steps of the schema: a library made by an older Visualis.
std::vector<visualis::Migration> olderSchema(int version)
{
    const std::vector<visualis::Migration> &all = Library::migrations();
    return {all.begin(), all.begin() + version};
}

} // namespace

class RestoreTest : public QObject
{
    Q_OBJECT

private slots:
    // A second Mac's library has its own id, so the restore list shows every library's backups.
    void theListHasEveryLibrarysBackups()
    {
        TestLibrary a, b;
        QTemporaryDir backups;
        QVERIFY(a.backUp(backups.path(), kSunday, "library-a").ok());
        QVERIFY(b.backUp(backups.path(), kSunday.addDays(1), "library-b", true).ok());

        const QList<visualis::BackupEntry> all = visualis::listBackups(backups.path());
        QCOMPARE(all.size(), 2);
        QCOMPARE(all[0].libraryId, QStringLiteral("library-b"));
        QVERIFY(all[0].beforeRestore);
        QCOMPARE(all[1].libraryId, QStringLiteral("library-a"));
        QCOMPARE(all[1].created, kSunday);
        QVERIFY(!all[1].beforeRestore);
    }

    void inspectingABackupCountsWhatItHolds()
    {
        TestLibrary lib;
        QTemporaryDir backups;
        QVERIFY(lib.addSong("Amazing Grace") && lib.addSong("Be Thou My Vision"));
        QVERIFY(lib.addService("Sunday"));
        QVERIFY(!lib.addMedia("video bytes").isEmpty());
        const auto made = lib.backUp(backups.path(), kSunday, "library-a");
        QVERIFY2(made.ok(), qPrintable(made.error));

        const visualis::BackupSummary summary = visualis::inspectBackup(made.snapshot);
        QVERIFY2(summary.ok(), qPrintable(summary.error));
        QCOMPARE(summary.created, kSunday);
        QCOMPARE(summary.libraryId, QStringLiteral("library-a"));
        QCOMPARE(summary.schemaVersion, Library::latestVersion());
        QCOMPARE(summary.counts.songs, 2);
        QCOMPARE(summary.counts.services, 1);
        QCOMPARE(summary.counts.media, 1);
        QCOMPARE(summary.missingMedia, 0);
    }

    // Someone tidied the shared media folder by hand, or a synced folder hasn't downloaded it all.
    void inspectingCountsMediaMissingFromTheBackupFolder()
    {
        TestLibrary lib;
        QTemporaryDir backups;
        const QString file = lib.addMedia("video bytes");
        const auto made = lib.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());
        QVERIFY(QFile::remove(backups.filePath("Visualis Backups/media/" + file)));

        const visualis::BackupSummary summary = visualis::inspectBackup(made.snapshot);
        QVERIFY2(summary.ok(), qPrintable(summary.error));
        QCOMPARE(summary.missingMedia, 1);
    }

    void aBackupFromANewerVisualisIsRefused()
    {
        TestLibrary lib(newerSchema());
        QVERIFY(lib.library);
        QTemporaryDir backups;
        const auto made = lib.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());

        const visualis::BackupSummary summary = visualis::inspectBackup(made.snapshot);
        QVERIFY(!summary.ok());
        QVERIFY2(summary.error.contains("newer Visualis"), qPrintable(summary.error));
    }

    // Counting doesn't depend on tables a newer schema added.
    void aBackupFromAnOlderVisualisCanBeInspected()
    {
        TestLibrary lib(olderSchema(3));
        QVERIFY(lib.library && lib.addSong("Amazing Grace"));
        QTemporaryDir backups;
        const auto made = lib.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());

        const visualis::BackupSummary summary = visualis::inspectBackup(made.snapshot);
        QVERIFY2(summary.ok(), qPrintable(summary.error));
        QCOMPARE(summary.schemaVersion, 3);
        QCOMPARE(summary.counts.songs, 1);
        QCOMPARE(summary.counts.media, 0);
    }

    void aFolderWithoutAManifestIsntABackup()
    {
        QTemporaryDir folder;
        QVERIFY(writeFile(folder.filePath("library.sqlite"), "not really"));
        const visualis::BackupSummary summary = visualis::inspectBackup(folder.path());
        QVERIFY(!summary.ok());
        QVERIFY(!summary.error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(RestoreTest)
#include "tst_restore.moc"

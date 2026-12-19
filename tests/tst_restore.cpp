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
};

QTEST_GUILESS_MAIN(RestoreTest)
#include "tst_restore.moc"

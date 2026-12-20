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
// how the backups are made.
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

// Runs `sql` with a new id bound first, then `values` bound in order.
bool insert(Library &library, const QString &sql, const QVariantList &values)
{
    QSqlQuery q(library.database());
    q.prepare(sql);
    q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
    for (const QVariant &v : values)
        q.addBindValue(v);
    return q.exec();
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
        return insert(*library, QStringLiteral("INSERT INTO song (id, title, created_at, updated_at) VALUES (?, ?, '', '')"), {title});
    }
    bool addService(const QString &title)
    {
        return insert(*library, QStringLiteral("INSERT INTO service (id, title, created_at, updated_at) VALUES (?, ?, '', '')"), {title});
    }
    // Adds `bytes` as a media file with its media_asset row, and returns its path relative to
    // media/.
    QString addMedia(const QByteArray &bytes)
    {
        const QString hash = hashOf(bytes);
        const QString file = visualis::mediaFileFor(hash, QStringLiteral("mp4"));
        if (!writeFile(library->mediaPath() + u'/' + file, bytes))
            return {};
        const bool saved = insert(*library, QStringLiteral("INSERT INTO media_asset (id, content_hash, file, kind, created_at) "
                                                           "VALUES (?, ?, ?, 'video', '')"),
                                  {hash, file});
        return saved ? file : QString();
    }
    visualis::BackupResult backUp(const QString &backupFolder, const QDateTime &when, const QString &id,
                                  bool beforeRestore = false, int keep = 10) const
    {
        visualis::BackupSource source{library->databasePath(), library->mediaPath(), id};
        source.beforeRestore = beforeRestore;
        return visualis::backUpLibrary(source, backupFolder, keep, when);
    }
};

// The current schema plus one step, as in a library made by a newer Visualis.
std::vector<visualis::Migration> newerSchema()
{
    std::vector<visualis::Migration> migrations = Library::migrations();
    migrations.push_back({Library::latestVersion() + 1, {QStringLiteral("CREATE TABLE from_the_future (x)")}});
    return migrations;
}

// The first `version` steps of the schema, as in a library made by an older Visualis.
std::vector<visualis::Migration> olderSchema(int version)
{
    const std::vector<visualis::Migration> &all = Library::migrations();
    return {all.begin(), all.begin() + version};
}

// Finishes a restore into the closed library in `folder`. Backs the library up into
// `backupFolder` first.
visualis::FinishResult finish(const QString &folder, const QString &backupFolder)
{
    return visualis::finishRestore(folder, QStringLiteral("library-b"), backupFolder, 10, kSunday.addDays(7));
}

QStringList songTitles(Library &library)
{
    QStringList titles;
    QSqlQuery q(library.database());
    q.exec(QStringLiteral("SELECT title FROM song ORDER BY title"));
    while (q.next())
        titles << q.value(0).toString();
    return titles;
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

    // Backups made before a restore count apart from the others toward the number kept. So a
    // restore never pushes out the oldest regular backup, which may be the one being restored,
    // and a restore and its undo don't push out two.
    void backupsMadeBeforeARestoreDontPushOutRegularOnes()
    {
        TestLibrary lib;
        QTemporaryDir backups;
        QVERIFY(lib.backUp(backups.path(), kSunday, "library-a", false, 1).ok());
        QVERIFY(lib.backUp(backups.path(), kSunday.addDays(1), "library-a", true, 1).ok());
        QCOMPARE(visualis::listBackups(backups.path()).size(), 2);

        QVERIFY(lib.backUp(backups.path(), kSunday.addDays(2), "library-a", true, 1).ok());
        const QList<visualis::BackupEntry> all = visualis::listBackups(backups.path());
        QCOMPARE(all.size(), 2);
        QCOMPARE(all[0].created, kSunday.addDays(2));
        QVERIFY(all[0].beforeRestore);
        QCOMPARE(all[1].created, kSunday);

        QVERIFY(lib.backUp(backups.path(), kSunday.addDays(3), "library-a", false, 1).ok());
        QCOMPARE(visualis::listBackups(backups.path()).size(), 2);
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

    // Someone tidied the shared media folder by hand, or a synced folder hasn't downloaded every
    // file.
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

    // The library stays open while the restore is staged. Only its media folder gains files.
    void stagingCopiesTheBackupsMediaIntoThisLibraryByHash()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        QVERIFY(mac1.addSong("Amazing Grace"));
        const QString video = mac1.addMedia("video bytes");
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());
        QVERIFY(mac2.addSong("Mac 2's own"));

        const visualis::RestoreResult staged = visualis::stageRestore(made.snapshot, mac2.folder);
        QVERIFY2(staged.ok(), qPrintable(staged.error));
        QCOMPARE(staged.mediaCopied, 1);
        QCOMPARE(staged.mediaMissing, 0);
        QCOMPARE(staged.counts.songs, 1);
        QCOMPARE(readAll(mac2.library->mediaPath() + u'/' + video), QByteArray("video bytes"));
        QCOMPARE(songTitles(*mac2.library), QStringList{"Mac 2's own"});
    }

    void mediaThisLibraryHasIsntCopiedAgain()
    {
        TestLibrary lib;
        QTemporaryDir backups;
        QVERIFY(!lib.addMedia("video bytes").isEmpty());
        const auto made = lib.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());

        const visualis::RestoreResult staged = visualis::stageRestore(made.snapshot, lib.folder);
        QVERIFY2(staged.ok(), qPrintable(staged.error));
        QCOMPARE(staged.mediaCopied, 0);
    }

    // A file whose content no longer matches its name is never copied into the library. The rest
    // of the restore continues, and the file's item shows as missing media.
    void aDamagedMediaFileIsSkippedAndCounted()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        const QString video = mac1.addMedia("video bytes");
        const QString still = mac1.addMedia("still bytes");
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());
        QVERIFY(writeFile(backups.filePath("Visualis Backups/media/" + video), "VIDEO BYTES"));

        const visualis::RestoreResult staged = visualis::stageRestore(made.snapshot, mac2.folder);
        QVERIFY2(staged.ok(), qPrintable(staged.error));
        QCOMPARE(staged.mediaCopied, 1);
        QCOMPARE(staged.mediaMissing, 1);
        QVERIFY(!QFileInfo::exists(mac2.library->mediaPath() + u'/' + video));
        QVERIFY(QFileInfo::exists(mac2.library->mediaPath() + u'/' + still));
    }

    // A backup copied from a read-only disc or share keeps its read-only permissions.
    void aReadOnlyBackupIsStillMigrated()
    {
        TestLibrary older(olderSchema(3)), lib;
        QTemporaryDir backups;
        const auto made = older.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());
        QVERIFY(QFile::setPermissions(made.snapshot + "/library.sqlite", QFile::ReadOwner | QFile::ReadUser));

        const visualis::RestoreResult staged = visualis::stageRestore(made.snapshot, lib.folder);
        QVERIFY2(staged.ok(), qPrintable(staged.error));
    }

    // The restore backs the library up into the backup folder first, so the restore refuses a
    // read-only backup folder at once and says why.
    void aReadOnlyBackupFolderIsRefusedClearly()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        const QString root = backups.filePath("Visualis Backups");
        const QFile::Permissions was = QFile::permissions(root);
        QVERIFY(QFile::setPermissions(root, QFile::ReadOwner | QFile::ExeOwner));
        const visualis::RestoreResult staged = visualis::stageRestore(made.snapshot, mac2.folder);
        QFile::setPermissions(root, was);
        QVERIFY(!staged.ok());
        QVERIFY2(staged.error.contains("read-only"), qPrintable(staged.error));
    }

    void stagingABackupFromANewerVisualisChangesNothing()
    {
        TestLibrary newer(newerSchema()), lib;
        QTemporaryDir backups;
        const QString video = newer.addMedia("video bytes");
        const auto made = newer.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());

        const visualis::RestoreResult staged = visualis::stageRestore(made.snapshot, lib.folder);
        QVERIFY(!staged.ok());
        QVERIFY2(staged.error.contains("newer Visualis"), qPrintable(staged.error));
        QVERIFY(!QFileInfo::exists(lib.library->mediaPath() + u'/' + video));
        QVERIFY(!QFileInfo::exists(lib.folder + "/restore.partial"));
    }

    void finishingReplacesTheClosedLibrarysDatabase()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        QVERIFY(mac1.addSong("Amazing Grace"));
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());
        QVERIFY(mac2.addSong("Mac 2's own"));
        QVERIFY(visualis::stageRestore(made.snapshot, mac2.folder).ok());
        mac2.library.reset();

        const visualis::FinishResult finished = finish(mac2.folder, backups.path());
        QVERIFY2(finished.ok(), qPrintable(finished.error));
        QVERIFY(!QFileInfo::exists(mac2.folder + "/restore.partial"));
        auto reopened = Library::open(mac2.folder);
        QVERIFY2(reopened.library, qPrintable(reopened.message));
        QCOMPARE(songTitles(*reopened.library), QStringList{"Amazing Grace"});
    }

    // The restore first backs up the library as it was. Restoring that backup undoes the restore.
    void restoringTheBackupMadeFirstUndoesARestore()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        QVERIFY(mac1.addSong("Amazing Grace"));
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(mac2.addSong("Mac 2's own"));
        QVERIFY(visualis::stageRestore(made.snapshot, mac2.folder).ok());
        mac2.library.reset();
        const visualis::FinishResult finished = finish(mac2.folder, backups.path());
        QVERIFY2(finished.ok(), qPrintable(finished.error));

        const QList<visualis::BackupEntry> all = visualis::listBackups(backups.path());
        QCOMPARE(all.size(), 2);
        QCOMPARE(all[0].path, finished.before.snapshot);
        QCOMPARE(all[0].libraryId, QStringLiteral("library-b"));
        QVERIFY(all[0].beforeRestore);
        const visualis::RestoreResult undo = visualis::stageRestore(finished.before.snapshot, mac2.folder);
        QVERIFY2(undo.ok(), qPrintable(undo.error));
        const visualis::FinishResult undone = finish(mac2.folder, backups.path());
        QVERIFY2(undone.ok(), qPrintable(undone.error));
        auto reopened = Library::open(mac2.folder);
        QCOMPARE(songTitles(*reopened.library), QStringList{"Mac 2's own"});
    }

    // The library stays closed only while its database is backed up, because staging already
    // copied its media into the backup folder.
    void theBackupMadeWithTheLibraryClosedHasNoMediaLeftToCopy()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        const QString video = mac2.addMedia("Mac 2's video");
        QVERIFY(visualis::stageRestore(made.snapshot, mac2.folder).ok());
        QCOMPARE(readAll(backups.filePath("Visualis Backups/media/" + video)), QByteArray("Mac 2's video"));
        mac2.library.reset();

        const visualis::FinishResult finished = finish(mac2.folder, backups.path());
        QVERIFY2(finished.ok(), qPrintable(finished.error));
        QCOMPARE(finished.before.filesCopied, 0);
    }

    void aLibraryThatCantBeBackedUpFirstIsntReplaced()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(mac2.addSong("Mac 2's own"));
        QVERIFY(visualis::stageRestore(made.snapshot, mac2.folder).ok());
        mac2.library.reset();

        const visualis::FinishResult finished = finish(mac2.folder, backups.filePath("unplugged drive"));
        QVERIFY(!finished.ok());
        QVERIFY(!finished.before.ok());
        QVERIFY(!QFileInfo::exists(mac2.folder + "/restore.partial"));
        auto reopened = Library::open(mac2.folder);
        QCOMPARE(songTitles(*reopened.library), QStringList{"Mac 2's own"});
    }

    // Staging migrates an older backup to this schema, so a failed step never touches the
    // library.
    void aBackupFromAnOlderVisualisIsMigrated()
    {
        TestLibrary older(olderSchema(3)), lib;
        QTemporaryDir backups;
        QVERIFY(older.addSong("Amazing Grace"));
        const auto made = older.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());
        const visualis::RestoreResult staged = visualis::stageRestore(made.snapshot, lib.folder);
        QVERIFY2(staged.ok(), qPrintable(staged.error));
        lib.library.reset();

        QVERIFY(finish(lib.folder, backups.path()).ok());
        auto reopened = Library::open(lib.folder);
        QVERIFY2(reopened.library, qPrintable(reopened.message));
        QCOMPARE(reopened.library->schemaVersion(), Library::latestVersion());
        QCOMPARE(songTitles(*reopened.library), QStringList{"Amazing Grace"});
    }

    // Changes that another program wrote and that are still in the write-ahead log would be lost,
    // or, worse, applied to the restored database.
    void finishingRefusesWhileAnotherProgramHasUnsavedChanges()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(made.ok());
        QVERIFY(mac2.addSong("Mac 2's own"));
        QVERIFY(visualis::stageRestore(made.snapshot, mac2.folder).ok());
        mac2.library.reset();
        QVERIFY(writeFile(mac2.folder + "/library.sqlite-wal", "another program's changes"));

        QVERIFY(!finish(mac2.folder, backups.path()).ok());
        QVERIFY(!QFileInfo::exists(mac2.folder + "/restore.partial"));
        QVERIFY(QFile::remove(mac2.folder + "/library.sqlite-wal"));
        auto reopened = Library::open(mac2.folder);
        QVERIFY2(reopened.library, qPrintable(reopened.message));
        QCOMPARE(songTitles(*reopened.library), QStringList{"Mac 2's own"});
    }

    // Another Visualis that opened the library meanwhile would have the database replaced under
    // it, so finishing takes the library's lock as opening it does.
    void finishingRefusesWhileTheLibraryIsOpen()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(mac2.addSong("Mac 2's own"));
        QVERIFY(visualis::stageRestore(made.snapshot, mac2.folder).ok());

        const visualis::FinishResult finished = finish(mac2.folder, backups.path());
        QVERIFY(!finished.ok());
        QVERIFY2(finished.error.contains("open in"), qPrintable(finished.error));
        QCOMPARE(songTitles(*mac2.library), QStringList{"Mac 2's own"});
        QCOMPARE(visualis::listBackups(backups.path()).size(), 1);   // no backup made either
    }

    void finishingWithNothingStagedFails()
    {
        TestLibrary lib;
        QVERIFY(lib.addSong("Kept"));
        lib.library.reset();
        QTemporaryDir backups;
        QVERIFY(!finish(lib.folder, backups.path()).ok());
        auto reopened = Library::open(lib.folder);
        QCOMPARE(songTitles(*reopened.library), QStringList{"Kept"});
    }

    void discardingRemovesWhatWasStaged()
    {
        TestLibrary mac1, mac2;
        QTemporaryDir backups;
        const auto made = mac1.backUp(backups.path(), kSunday, "library-a");
        QVERIFY(visualis::stageRestore(made.snapshot, mac2.folder).ok());
        QVERIFY(QFileInfo::exists(mac2.folder + "/restore.partial"));
        visualis::discardRestore(mac2.folder);
        QVERIFY(!QFileInfo::exists(mac2.folder + "/restore.partial"));
    }

    // The acceptance test of #351. Last week's backup from the church's Mac is restored on a
    // second Mac whose library is in another folder and has its own id.
    void lastWeeksBackupRestoresOnASecondMac()
    {
        TestLibrary churchMac, secondMac;
        QTemporaryDir drive;
        QVERIFY(churchMac.addSong("Amazing Grace") && churchMac.addService("Sunday"));
        QVERIFY(churchMac.library->setSetting("church.name", "Grace Church").ok());
        const QString video = churchMac.addMedia("video bytes");
        const QString id = visualis::backupLibraryId(*churchMac.library);
        QVERIFY(churchMac.backUp(drive.path(), kSunday.addDays(-7), id).ok());
        churchMac.library.reset();
        churchMac.dir.remove();   // the church's Mac died

        const QList<visualis::BackupEntry> found = visualis::listBackups(drive.path());
        QCOMPARE(found.size(), 1);
        QVERIFY(found[0].libraryId != visualis::backupLibraryId(*secondMac.library));
        QVERIFY(visualis::inspectBackup(found[0].path).ok());
        QVERIFY(visualis::stageRestore(found[0].path, secondMac.folder).ok());
        secondMac.library.reset();
        QVERIFY(finish(secondMac.folder, drive.path()).ok());

        auto restored = Library::open(secondMac.folder);
        QVERIFY2(restored.library, qPrintable(restored.message));
        QCOMPARE(restored.library->setting("church.name"), QStringLiteral("Grace Church"));
        QCOMPARE(visualis::countLibrary(*restored.library).services, 1);
        QCOMPARE(readAll(restored.library->mediaPath() + u'/' + video), QByteArray("video bytes"));
        // The restored library continues the church's backups.
        QCOMPARE(visualis::backupLibraryId(*restored.library), id);
    }

    void finishingOverCorruptLibraryMovesDatabaseAndSidecarsAside()
    {
        TestLibrary good, broken;
        QTemporaryDir backups;
        QVERIFY(good.addSong("Amazing Grace"));
        const QString media = good.addMedia("background bytes");
        const auto made = good.backUp(backups.path(), kSunday, "church-mac");
        QVERIFY(made.ok());

        broken.library.reset();
        const QString db = Library::databasePath(broken.folder);
        {
            QFile f(db);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("not a sqlite database");
        }
        {
            QFile wal(db + "-wal");
            QVERIFY(wal.open(QIODevice::WriteOnly | QIODevice::Truncate));
            wal.write("orphan wal bytes");
        }
        {
            QFile shm(db + "-shm");
            QVERIFY(shm.open(QIODevice::WriteOnly | QIODevice::Truncate));
            shm.write("orphan shm bytes");
        }
        {
            QFile journal(db + "-journal");
            QVERIFY(journal.open(QIODevice::WriteOnly | QIODevice::Truncate));
            journal.write("orphan journal bytes");
        }

        const auto staged = visualis::stageRestore(made.snapshot, broken.folder, nullptr, false);
        QVERIFY2(staged.ok(), qPrintable(staged.error));
        const auto finished = visualis::finishRestoreUnopenable(broken.folder, kSunday.addDays(7));
        QVERIFY2(finished.ok(), qPrintable(finished.error));
        QVERIFY(!finished.movedAside.isEmpty());
        QVERIFY(QFileInfo(finished.movedAside).fileName().startsWith("library.sqlite.before-restore-"));
        QCOMPARE(readAll(finished.movedAside), QByteArray("not a sqlite database"));
        QCOMPARE(readAll(finished.movedAside + "-wal"), QByteArray("orphan wal bytes"));
        QCOMPARE(readAll(finished.movedAside + "-shm"), QByteArray("orphan shm bytes"));
        QCOMPARE(readAll(finished.movedAside + "-journal"), QByteArray("orphan journal bytes"));
        QVERIFY(!QFileInfo::exists(db + "-wal"));
        QVERIFY(!QFileInfo::exists(db + "-shm"));
        QVERIFY(!QFileInfo::exists(db + "-journal"));
        QVERIFY(!QFileInfo::exists(broken.folder + "/restore.partial"));

        auto restored = Library::open(broken.folder);
        QVERIFY2(restored.library, qPrintable(restored.message));
        QCOMPARE(songTitles(*restored.library), QStringList{"Amazing Grace"});
        QCOMPARE(readAll(restored.library->mediaPath() + u'/' + media), QByteArray("background bytes"));
    }

    void movingCorruptDatabaseAsideAvoidsOverwritingAnEarlierCopy()
    {
        TestLibrary good, broken;
        QTemporaryDir backups;
        QVERIFY(good.addSong("Amazing Grace"));
        const auto made = good.backUp(backups.path(), kSunday, "church-mac");
        QVERIFY(made.ok());

        broken.library.reset();
        const QString db = Library::databasePath(broken.folder);
        {
            QFile f(db);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("first corrupt");
        }
        QVERIFY(visualis::stageRestore(made.snapshot, broken.folder, nullptr, false).ok());
        const auto first = visualis::finishRestoreUnopenable(broken.folder, kSunday.addDays(7));
        QVERIFY2(first.ok(), qPrintable(first.error));

        {
            QFile f(db);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("second corrupt");
        }
        QVERIFY(visualis::stageRestore(made.snapshot, broken.folder, nullptr, false).ok());
        const auto second = visualis::finishRestoreUnopenable(broken.folder, kSunday.addDays(7));
        QVERIFY2(second.ok(), qPrintable(second.error));

        QVERIFY(second.movedAside != first.movedAside);
        QCOMPARE(readAll(first.movedAside), QByteArray("first corrupt"));
        QCOMPARE(readAll(second.movedAside), QByteArray("second corrupt"));
    }

    void finishingUnopenableRefusesWhileAnotherProcessHoldsTheLock()
    {
        TestLibrary good, openLib;
        QTemporaryDir backups;
        const auto made = good.backUp(backups.path(), kSunday, "church-mac");
        QVERIFY(made.ok());
        QVERIFY(openLib.addSong("Keep Me"));
        QVERIFY(visualis::stageRestore(made.snapshot, openLib.folder, nullptr, false).ok());

        const auto finished = visualis::finishRestoreUnopenable(openLib.folder, kSunday.addDays(7));
        QVERIFY(!finished.ok());
        QVERIFY2(finished.error.contains("open in"), qPrintable(finished.error));
        QVERIFY(finished.movedAside.isEmpty());
        QCOMPARE(songTitles(*openLib.library), QStringList{"Keep Me"});
    }
};

QTEST_GUILESS_MAIN(RestoreTest)
#include "tst_restore.moc"

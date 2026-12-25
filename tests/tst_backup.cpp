#include "library/backup.h"
#include "library/library.h"
#include "media/mediafiles.h"
#include "unreadabletable.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using visualis::Library;

namespace {

const QDateTime kMonday(QDate(2026, 12, 14), QTime(9, 0), QTimeZone::UTC);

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

// Writes the lock file QLockFile would write for process `pid` named `app` (this one's when
// empty) on this Mac, but without holding it: what a process leaves when the lock can't be
// deleted, or what another Mac's lock looks like on a shared folder.
bool writeLeftLock(const QString &path, qint64 pid, const QString &app)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QByteArray contents;
    {
        QLockFile model(path);
        if (!model.tryLock(0))
            return false;
        contents = readAll(path);
    }   // unlocked and deleted
    QList<QByteArray> lines = contents.split('\n');
    if (lines.size() < 3)
        return false;
    lines[0] = QByteArray::number(pid);
    if (!app.isEmpty())
        lines[1] = app.toUtf8();
    return writeFile(path, lines.join('\n'));
}

QString hashOf(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// A library opened in a temporary folder, with media files named the way imports name them.
struct TestLibrary {
    QTemporaryDir dir;
    std::unique_ptr<Library> library;

    TestLibrary() : library(Library::open(dir.path()).library) {}

    // Adds `bytes` as a media file and returns its path relative to media/.
    QString addMedia(const QByteArray &bytes, const QString &extension = QStringLiteral("mp4"))
    {
        const QString file = visualis::mediaFileFor(hashOf(bytes), extension);
        return writeFile(library->mediaPath() + u'/' + file, bytes) ? file : QString();
    }
    QString addThumbnail(const QByteArray &forBytes)
    {
        const QString file = visualis::thumbnailFile(hashOf(forBytes));
        return writeFile(library->mediaPath() + u'/' + file, "thumb of " + forBytes) ? file : QString();
    }
    visualis::BackupSource source(const QString &id = QStringLiteral("library-a")) const
    {
        return {library->databasePath(), library->mediaPath(), id};
    }
    visualis::BackupResult backUp(const QString &folder, int keep, const QDateTime &when,
                                  const std::atomic_bool *stop = nullptr) const
    {
        return visualis::backUpLibrary(source(), folder, keep, when, stop);
    }
};

QString pool(const QTemporaryDir &backupDir)
{
    return backupDir.filePath("Visualis Backups/media");
}

// Builds a library folder by hand from a snapshot's database and the media its manifest lists,
// copied from the backup's shared media folder. This shows that a backup holds everything a
// library needs. tst_restore tests the restore itself.
bool restoreInto(const QString &snapshot, const QString &folder)
{
    QDir().mkpath(folder + "/media");
    if (!QFile::copy(snapshot + "/library.sqlite", folder + "/library.sqlite"))
        return false;
    const QJsonObject manifest = QJsonDocument::fromJson(readAll(snapshot + "/manifest.json")).object();
    const QString shared = QFileInfo(snapshot).absolutePath() + "/media/";
    for (const QJsonValue &v : manifest.value("media").toArray()) {
        const QString file = v.toObject().value("file").toString();
        QDir().mkpath(QFileInfo(folder + "/media/" + file).absolutePath());
        if (!QFile::copy(shared + file, folder + "/media/" + file))
            return false;
    }
    return true;
}

} // namespace

class BackupTest : public QObject
{
    Q_OBJECT

private slots:
    // An export (#352) into the backup folder stages its own .partial folder there.
    void aBackupLeavesOtherProgramsPartialFoldersAlone()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const QString exporting = backupDir.filePath("Visualis Backups/Visualis Library 2026-12-14 090000.partial");
        const QString leftover = backupDir.filePath("Visualis Backups/2026-12-13 090000 2.partial");
        QVERIFY(QDir().mkpath(exporting));
        QVERIFY(QDir().mkpath(leftover));

        const visualis::BackupResult result = lib.backUp(backupDir.path(), 10, kMonday);

        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(QFileInfo(exporting).isDir());
        QVERIFY(!QFileInfo::exists(leftover));
    }

    void aBackupRestoresToTheSameLibrary()
    {
        TestLibrary lib;
        QTemporaryDir backupDir, restoreDir;
        QVERIFY(lib.library->setSetting("church.name", "Grace Church").ok());
        const QString video = lib.addMedia("video bytes");
        const QString thumb = lib.addThumbnail("video bytes");

        const visualis::BackupResult result = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(restoreInto(result.snapshot, restoreDir.path()));
        // This lets a restore refuse a backup from a newer Visualis.
        const QJsonObject manifest = QJsonDocument::fromJson(readAll(result.snapshot + "/manifest.json")).object();
        QCOMPARE(manifest.value("schemaVersion").toInt(), Library::latestVersion());

        auto restored = Library::open(restoreDir.path());
        QVERIFY2(restored.library, qPrintable(restored.message));
        QCOMPARE(restored.library->setting("church.name"), QStringLiteral("Grace Church"));
        QCOMPARE(readAll(restoreDir.filePath("media/" + video)), QByteArray("video bytes"));
        QCOMPARE(readAll(restoreDir.filePath("media/" + thumb)), QByteArray("thumb of video bytes"));
    }

    void aBackupIsToldApartFromALibrary()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const visualis::BackupResult result = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(visualis::isBackup(result.snapshot));
        QVERIFY(!visualis::isBackup(lib.library->folder()));
        QVERIFY(!visualis::isBackup(backupDir.path()));

        QVERIFY(visualis::holdsBackups(QDir(backupDir.path()).filePath("Visualis Backups")));
        QVERIFY(!visualis::holdsBackups(backupDir.path()));   // it holds the backups folder, not backups
        QVERIFY(!visualis::holdsBackups(lib.library->folder()));
    }

    void aSecondBackupCopiesOnlyNewMedia()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        lib.addMedia("video bytes");
        const auto first = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY2(first.ok(), qPrintable(first.error));
        QCOMPARE(first.filesCopied, 1);

        lib.addMedia("still", "png");
        const auto second = lib.backUp(backupDir.path(), 10, kMonday.addDays(1));
        QVERIFY2(second.ok(), qPrintable(second.error));
        QCOMPARE(second.filesCopied, 1);
        QVERIFY(first.snapshot != second.snapshot);
    }

    // Covers imports in progress and files in media/ that Visualis didn't name.
    void onlyTheLibrarysOwnMediaIsBackedUp()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        QVERIFY(writeFile(lib.library->mediaPath() + "/.partial/1234.mp4", "half a video"));
        QVERIFY(writeFile(lib.library->mediaPath() + "/notes.txt", "someone's"));
        const auto result = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.filesCopied, 0);
    }

    void keepsOnlyTheNewestBackups()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const QString old = lib.addMedia("only in the first");
        const QString kept = lib.addMedia("in all three", "png");
        QVERIFY(lib.backUp(backupDir.path(), 2, kMonday).ok());
        QVERIFY(QFile::remove(lib.library->mediaPath() + u'/' + old));
        const auto second = lib.backUp(backupDir.path(), 2, kMonday.addDays(1));
        const auto third = lib.backUp(backupDir.path(), 2, kMonday.addDays(2));
        QVERIFY2(third.ok(), qPrintable(third.error));

        const QList<visualis::BackupEntry> backups = visualis::listBackups(backupDir.path(), "library-a");
        QCOMPARE(backups.size(), 2);
        QCOMPARE(backups[0].path, third.snapshot);   // newest first
        QCOMPARE(backups[0].created, kMonday.addDays(2));
        QCOMPARE(backups[1].path, second.snapshot);
        QVERIFY(!QFileInfo::exists(pool(backupDir) + u'/' + old));
        QCOMPARE(readAll(pool(backupDir) + u'/' + kept), QByteArray("in all three"));
    }

    void leavesFoldersItDidNotMake()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        QVERIFY(writeFile(backupDir.filePath("Visualis Backups/2020-01-01 000000/notes.txt"), "someone's"));
        QVERIFY(writeFile(backupDir.filePath("Visualis Backups/Photos/a.jpg"), "someone's"));
        QVERIFY(lib.backUp(backupDir.path(), 1, kMonday).ok());
        QVERIFY(lib.backUp(backupDir.path(), 1, kMonday.addDays(1)).ok());
        QCOMPARE(visualis::listBackups(backupDir.path(), "library-a").size(), 1);
        QVERIFY(QFileInfo::exists(backupDir.filePath("Visualis Backups/2020-01-01 000000/notes.txt")));
        QVERIFY(QFileInfo::exists(backupDir.filePath("Visualis Backups/Photos/a.jpg")));
    }

    // A backup whose manifest this Visualis can't read may still need its media. The manifest can
    // be unreadable because a newer Visualis wrote it, because it is damaged, or because a synced
    // folder hasn't downloaded it yet.
    void aBackupItCantReadKeepsItsMedia_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QByteArray>("contents");
        QTest::newRow("newer Visualis") << "manifest.json" << QByteArray(R"({"format": 2, "media": []})");
        QTest::newRow("damaged") << "manifest.json" << QByteArray("{\"format\": 1, \"med");
        QTest::newRow("not downloaded (iCloud)") << ".manifest.json.icloud" << QByteArray("placeholder");
    }

    void aBackupItCantReadKeepsItsMedia()
    {
        QFETCH(QString, file);
        QFETCH(QByteArray, contents);
        TestLibrary lib;
        QTemporaryDir backupDir;
        const QString video = lib.addMedia("video bytes");
        const auto first = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY(QFile::remove(first.snapshot + "/manifest.json"));
        QVERIFY(writeFile(first.snapshot + u'/' + file, contents));

        QVERIFY(QFile::remove(lib.library->mediaPath() + u'/' + video));
        const auto second = lib.backUp(backupDir.path(), 10, kMonday.addDays(1));
        QVERIFY2(second.ok(), qPrintable(second.error));
        QCOMPARE(readAll(pool(backupDir) + u'/' + video), QByteArray("video bytes"));
        QVERIFY(QFileInfo::exists(first.snapshot));
        // Said, so a pool that stops shrinking has a reason the church can act on.
        QCOMPARE(second.cleanupBlockedBy, QFileInfo(first.snapshot).fileName());
    }

    // Two libraries back up into one folder, for example from a second Mac on a synced folder.
    // Each library keeps its own `keep` count, its own last backup and the media its backups need.
    void anotherLibrarysBackupsAreLeftAlone()
    {
        TestLibrary a, b;
        QTemporaryDir backupDir;
        const QString onlyB = b.addMedia("only in b");
        QVERIFY(visualis::backUpLibrary(b.source("library-b"), backupDir.path(), 1, kMonday).ok());
        QVERIFY(a.backUp(backupDir.path(), 1, kMonday.addDays(1)).ok());
        QVERIFY(a.backUp(backupDir.path(), 1, kMonday.addDays(2)).ok());

        QCOMPARE(visualis::listBackups(backupDir.path(), "library-a").size(), 1);
        const QList<visualis::BackupEntry> bs = visualis::listBackups(backupDir.path(), "library-b");
        QCOMPARE(bs.size(), 1);
        QCOMPARE(bs[0].created, kMonday);
        QCOMPARE(readAll(pool(backupDir) + u'/' + onlyB), QByteArray("only in b"));
    }

    // The Mac's clock was ahead at an earlier backup. The new backup is kept, even with keep 1,
    // and the future-dated one goes.
    void aBackupDatedInTheFutureDoesntPushOutTheNewOne()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        QVERIFY(lib.backUp(backupDir.path(), 1, kMonday.addYears(1)).ok());
        const auto now = lib.backUp(backupDir.path(), 1, kMonday);
        QVERIFY2(now.ok(), qPrintable(now.error));
        QVERIFY(QFileInfo::exists(now.snapshot));
        const QList<visualis::BackupEntry> kept = visualis::listBackups(backupDir.path(), "library-a");
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept[0].path, now.snapshot);
    }

    void twoBackupsWithTheSameTimeKeepTheNewOne()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        for (int i = 0; i < 5; ++i) {
            const auto result = lib.backUp(backupDir.path(), 1, kMonday);
            QVERIFY2(result.ok(), qPrintable(result.error));
            QVERIFY(QFileInfo::exists(result.snapshot));
        }
    }

    // An old backup that can't be deleted (locked files, another user's on a shared drive) stays
    // whole, with its media.
    void anOldBackupItCantDeleteKeepsItsMedia()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const QString video = lib.addMedia("video bytes");
        const auto old = lib.backUp(backupDir.path(), 1, kMonday);
        QVERIFY(QFile::remove(lib.library->mediaPath() + u'/' + video));
        const auto readOnly = QFileDevice::ReadOwner | QFileDevice::ExeOwner;
        QVERIFY(QFile::setPermissions(old.snapshot, readOnly));
        const auto next = lib.backUp(backupDir.path(), 1, kMonday.addDays(1));
        QFile::setPermissions(old.snapshot, readOnly | QFileDevice::WriteOwner);
        QVERIFY2(next.ok(), qPrintable(next.error));
        QVERIFY(QFileInfo::exists(old.snapshot + "/manifest.json"));
        QCOMPARE(readAll(pool(backupDir) + u'/' + video), QByteArray("video bytes"));
    }

    // The library's media folder is a link to a drive that's unplugged: a backup without media
    // would, after N of them, let the shared media go.
    void aMissingMediaFolderFailsTheBackup()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const visualis::BackupSource source{lib.library->databasePath(), lib.dir.filePath("gone/media"), "library-a"};
        const auto result = visualis::backUpLibrary(source, backupDir.path(), 10, kMonday);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("media folder"), qPrintable(result.error));
        QVERIFY(visualis::listBackups(backupDir.path(), "library-a").isEmpty());
    }

    // An unplugged drive's path under /Volumes is a missing folder. Creating it would put the
    // backup on the Mac's own disk, and the backup would be lost along with the Mac.
    void aMissingFolderIsReportedNotCreated()
    {
        TestLibrary lib;
        QTemporaryDir tmp;
        const QString unplugged = tmp.filePath("Backup Drive");
        const auto result = lib.backUp(unplugged, 10, kMonday);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("Backup Drive"), qPrintable(result.error));
        QVERIFY(!QFileInfo::exists(unplugged));
    }

    void aFailedBackupKeepsTheOldOnesAndLeavesNoPart()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const auto good = lib.backUp(backupDir.path(), 1, kMonday);
        QVERIFY(good.ok());

        const QString unreadable = lib.library->mediaPath() + u'/' + lib.addMedia("can't read me");
        QVERIFY(QFile::setPermissions(unreadable, QFileDevice::Permissions()));
        const auto failed = lib.backUp(backupDir.path(), 1, kMonday.addDays(1));
        QFile::setPermissions(unreadable, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QVERIFY(!failed.ok());
        QVERIFY2(failed.error.contains(QFileInfo(unreadable).fileName()), qPrintable(failed.error));

        const QList<visualis::BackupEntry> kept = visualis::listBackups(backupDir.path(), "library-a");
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept[0].path, good.snapshot);
        const QStringList left = QDir(backupDir.filePath("Visualis Backups")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QVERIFY2(!left.join(u',').contains(".partial"), qPrintable(left.join(u',')));
    }

    // An interrupted backup leaves parts behind, for example when the Mac sleeps or someone pulls
    // the drive.
    void removesWhatAnInterruptedBackupLeft()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const QString root = backupDir.filePath("Visualis Backups");
        QVERIFY(writeFile(root + "/2026-12-01 080000.partial/library.sqlite", "half"));
        QVERIFY(writeFile(root + "/media/.partial/1234.mp4", "half"));
        QVERIFY(lib.backUp(backupDir.path(), 10, kMonday).ok());
        QVERIFY(!QFileInfo::exists(root + "/2026-12-01 080000.partial"));
        QVERIFY(!QFileInfo::exists(root + "/media/.partial/1234.mp4"));
    }

    // Another Visualis backing up into the same folder would remove this backup's half-made parts.
    void aFolderAnotherBackupIsUsingIsRefused()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        QVERIFY(QDir().mkpath(backupDir.filePath("Visualis Backups")));
        QLockFile other(backupDir.filePath("Visualis Backups/backup.lock"));
        QVERIFY(other.tryLock(0));
        const auto result = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("another backup", Qt::CaseInsensitive), qPrintable(result.error));
        QVERIFY(visualis::listBackups(backupDir.path(), "library-a").isEmpty());
    }

    // A long first backup holds the lock for minutes. QLockFile's default would call it stale
    // after 30 s and let another Visualis take it. That Visualis is another live process whose
    // lock has no flock, as on a network or synced folder.
    void aLongRunningBackupKeepsItsLock()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        QProcess other;
        other.start("sleep", {"60"});
        QVERIFY(other.waitForStarted());
        const QString lockPath = backupDir.filePath("Visualis Backups/backup.lock");
        QVERIFY(writeLeftLock(lockPath, other.processId(), "sleep"));
        QFile file(lockPath);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(-120), QFileDevice::FileModificationTime));
        file.close();
        const auto result = lib.backUp(backupDir.path(), 10, kMonday);
        other.kill();
        other.waitForFinished();
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("another backup", Qt::CaseInsensitive), qPrintable(result.error));
    }

    // A backup this Visualis ran left its lock behind: the drive went away before it could be
    // deleted. Visualis is still running, so the lock never looks stale; it mustn't block every
    // backup until Visualis quits.
    void aLockThisVisualisLeftBehindIsTakenOver()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const QString lockPath = backupDir.filePath("Visualis Backups/backup.lock");
        QVERIFY(writeLeftLock(lockPath, QCoreApplication::applicationPid(), QString()));
        const auto result = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
    }

    // A drive macOS mounted read-only: nothing is running, the folder just can't be written.
    void aReadOnlyFolderIsReportedAsSuch()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const QString root = backupDir.filePath("Visualis Backups");
        QVERIFY(QDir().mkpath(root));
        QVERIFY(QFile::setPermissions(root, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        const auto result = lib.backUp(backupDir.path(), 10, kMonday);
        QFile::setPermissions(root, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("can't write", Qt::CaseInsensitive), qPrintable(result.error));
    }

    void aStoppedBackupLeavesNothing()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        lib.addMedia("video bytes");
        const std::atomic_bool stop = true;
        const auto result = lib.backUp(backupDir.path(), 10, kMonday, &stop);
        QVERIFY(result.cancelled);
        QVERIFY(!result.ok());
        QCOMPARE(QDir(backupDir.filePath("Visualis Backups")).entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList());
    }

    // The operator keeps editing during a backup. The backup reads a snapshot and never takes the
    // library's write lock.
    void backsUpWhileTheLibraryIsBeingWritten()
    {
        TestLibrary lib;
        QTemporaryDir backupDir, restoreDir;
        QVERIFY(lib.library->setSetting("church.name", "Grace Church").ok());
        Library::Transaction editing(*lib.library, Library::Transaction::Lock::NowOrBusy);
        QVERIFY(editing.ok());
        QVERIFY(lib.library->setSetting("church.name", "Not yet saved").ok());

        const auto result = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(editing.commit(), QString());

        QVERIFY(restoreInto(result.snapshot, restoreDir.path()));
        auto restored = Library::open(restoreDir.path());
        QVERIFY2(restored.library, qPrintable(restored.message));
        QCOMPARE(restored.library->setting("church.name"), QStringLiteral("Grace Church"));
    }

    // The operator presses Back Up Now twice, or someone sets the clock back to an earlier
    // backup's time.
    void twoBackupsWithTheSameTimeAreBothKept()
    {
        TestLibrary lib;
        QTemporaryDir backupDir;
        const auto first = lib.backUp(backupDir.path(), 10, kMonday);
        const auto second = lib.backUp(backupDir.path(), 10, kMonday);
        QVERIFY2(second.ok(), qPrintable(second.error));
        QVERIFY(first.snapshot != second.snapshot);
        QCOMPARE(visualis::listBackups(backupDir.path(), "library-a").size(), 2);
    }

    // Visualis makes the id that files backups once and keeps it in the library, so a restored
    // copy continues the same backups.
    void aLibrarysBackupIdIsKept()
    {
        TestLibrary lib;
        const QString id = visualis::backupLibraryId(*lib.library);
        QVERIFY(!id.isEmpty());
        QCOMPARE(visualis::backupLibraryId(*lib.library), id);
        TestLibrary other;
        QVERIFY(visualis::backupLibraryId(*other.library) != id);

        // #610. A failed read doesn't mean that the library has no id. With a new id, the library would no
        // longer match its backups. The reason must not blame another program.
        visualis::NoBackupId problem;
        UnreadableTable settings(lib.library->database(), "setting");
        QVERIFY(settings.hide());
        QCOMPARE(visualis::backupLibraryId(*lib.library, &problem), QString());
        QVERIFY2(!problem.busy && !problem.why.isEmpty() && !problem.why.contains("another program"), qPrintable(problem.why));
        QVERIFY(settings.restore());
        QCOMPARE(visualis::backupLibraryId(*lib.library), id);
    }

    void whenAScheduledBackupIsDue_data()
    {
        using S = visualis::BackupSchedule;
        QTest::addColumn<S>("schedule");
        QTest::addColumn<QDateTime>("last");   // invalid: no backup yet
        QTest::addColumn<QDateTime>("now");
        QTest::addColumn<bool>("due");
        const QDateTime sunday(QDate(2026, 12, 13), QTime(8, 15), QTimeZone::UTC);
        QTest::newRow("off, never backed up") << S::Off << QDateTime() << sunday << false;
        QTest::newRow("daily, never backed up") << S::Daily << QDateTime() << sunday << true;
        QTest::newRow("daily, an hour ago") << S::Daily << sunday << sunday.addSecs(3600) << false;
        QTest::newRow("daily, yesterday a little later") << S::Daily << sunday << sunday.addSecs(23 * 3600) << true;
        QTest::newRow("weekly, yesterday") << S::Weekly << sunday << sunday.addDays(1) << false;
        QTest::newRow("weekly, next Sunday a little earlier") << S::Weekly << sunday << sunday.addDays(7).addSecs(-3600) << true;
        // The Mac's clock was wrong at the last backup. A backup dated in the future doesn't stop
        // scheduled backups forever.
        QTest::newRow("daily, last one in the future") << S::Daily << sunday.addDays(30) << sunday << true;
    }

    void whenAScheduledBackupIsDue()
    {
        QFETCH(visualis::BackupSchedule, schedule);
        QFETCH(QDateTime, last);
        QFETCH(QDateTime, now);
        QFETCH(bool, due);
        QCOMPARE(visualis::backupDue(schedule, last, now), due);
    }
};

QTEST_GUILESS_MAIN(BackupTest)
#include "tst_backup.moc"

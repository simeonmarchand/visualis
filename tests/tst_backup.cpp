#include "library/backup.h"
#include "library/library.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QTemporaryDir>
#include <QtTest>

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

// What #351 will do: a library folder from a snapshot's database and the media its manifest
// lists, taken from the backup's shared media folder.
bool restoreInto(const QString &snapshot, const QString &folder)
{
    QDir().mkpath(folder + "/media");
    if (!QFile::copy(snapshot + "/library.sqlite", folder + "/library.sqlite"))
        return false;
    const QJsonObject manifest = QJsonDocument::fromJson(readAll(snapshot + "/manifest.json")).object();
    const QString pool = QFileInfo(snapshot).absolutePath() + "/media/";
    for (const QJsonValue &v : manifest.value("media").toArray()) {
        const QString file = v.toObject().value("file").toString();
        QDir().mkpath(QFileInfo(folder + "/media/" + file).absolutePath());
        if (!QFile::copy(pool + file, folder + "/media/" + file))
            return false;
    }
    return true;
}

} // namespace

class BackupTest : public QObject
{
    Q_OBJECT

private slots:
    void aBackupRestoresToTheSameLibrary()
    {
        QTemporaryDir libDir, backupDir, restoreDir;
        auto r = Library::open(libDir.path());
        QVERIFY(r.library);
        QVERIFY(r.library->setSetting("church.name", "Grace Church").ok());
        QVERIFY(writeFile(r.library->mediaPath() + "/ab/abcdef.mp4", "video bytes"));
        QVERIFY(writeFile(r.library->mediaPath() + "/thumbs/abcdef.jpg", "thumb"));

        const visualis::BackupResult result =
            visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(restoreInto(result.snapshot, restoreDir.path()));
        // So a restore can refuse a backup from a newer Visualis.
        const QJsonObject manifest = QJsonDocument::fromJson(readAll(result.snapshot + "/manifest.json")).object();
        QCOMPARE(manifest.value("schemaVersion").toInt(), Library::latestVersion());

        auto restored = Library::open(restoreDir.path());
        QVERIFY2(restored.library, qPrintable(restored.message));
        QCOMPARE(restored.library->setting("church.name"), QStringLiteral("Grace Church"));
        QCOMPARE(readAll(restoreDir.filePath("media/ab/abcdef.mp4")), QByteArray("video bytes"));
        QCOMPARE(readAll(restoreDir.filePath("media/thumbs/abcdef.jpg")), QByteArray("thumb"));
    }

    void aSecondBackupCopiesOnlyNewMedia()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        QVERIFY(writeFile(r.library->mediaPath() + "/ab/abcdef.mp4", "video bytes"));
        const auto first = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday);
        QVERIFY2(first.ok(), qPrintable(first.error));
        QCOMPARE(first.filesCopied, 1);

        QVERIFY(writeFile(r.library->mediaPath() + "/cd/cdef01.png", "still"));
        const auto second = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10,
                                                    kMonday.addDays(1));
        QVERIFY2(second.ok(), qPrintable(second.error));
        QCOMPARE(second.filesCopied, 1);
        QVERIFY(first.snapshot != second.snapshot);
    }

    void importsInProgressAreLeftOut()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        QVERIFY(writeFile(r.library->mediaPath() + "/.partial/1234.mp4", "half a video"));
        const auto result = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.filesCopied, 0);
    }

    void keepsOnlyTheNewestBackups()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        const QString media = r.library->mediaPath();
        QVERIFY(writeFile(media + "/ab/old.mp4", "only in the first"));
        QVERIFY(writeFile(media + "/cd/kept.png", "in all three"));
        QVERIFY(visualis::backUpLibrary(r.library->databasePath(), media, backupDir.path(), 2, kMonday).ok());
        QVERIFY(QFile::remove(media + "/ab/old.mp4"));
        const auto second = visualis::backUpLibrary(r.library->databasePath(), media, backupDir.path(), 2, kMonday.addDays(1));
        const auto third = visualis::backUpLibrary(r.library->databasePath(), media, backupDir.path(), 2, kMonday.addDays(2));
        QVERIFY2(third.ok(), qPrintable(third.error));

        const QList<visualis::BackupEntry> kept = visualis::listBackups(backupDir.path());
        QCOMPARE(kept.size(), 2);
        QCOMPARE(kept[0].path, third.snapshot);   // newest first
        QCOMPARE(kept[0].created, kMonday.addDays(2));
        QCOMPARE(kept[1].path, second.snapshot);
        const QString pool = backupDir.filePath("Visualis Backups/media");
        QVERIFY(!QFileInfo::exists(pool + "/ab/old.mp4"));
        QCOMPARE(readAll(pool + "/cd/kept.png"), QByteArray("in all three"));
    }

    void leavesFoldersItDidNotMake()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        QVERIFY(writeFile(backupDir.filePath("Visualis Backups/2020-01-01 000000/notes.txt"), "someone's"));
        QVERIFY(writeFile(backupDir.filePath("Visualis Backups/Photos/a.jpg"), "someone's"));
        QVERIFY(visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 1, kMonday).ok());
        QVERIFY(visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 1, kMonday.addDays(1)).ok());
        QCOMPARE(visualis::listBackups(backupDir.path()).size(), 1);
        QVERIFY(QFileInfo::exists(backupDir.filePath("Visualis Backups/2020-01-01 000000/notes.txt")));
        QVERIFY(QFileInfo::exists(backupDir.filePath("Visualis Backups/Photos/a.jpg")));
    }

    // An unplugged drive's path under /Volumes is just a missing folder: creating it would put
    // the backup on the Mac's own disk, where it'd be lost with the Mac.
    void aMissingFolderIsReportedNotCreated()
    {
        QTemporaryDir libDir, tmp;
        auto r = Library::open(libDir.path());
        const QString unplugged = tmp.filePath("Backup Drive");
        const auto result = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), unplugged, 10, kMonday);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("Backup Drive"), qPrintable(result.error));
        QVERIFY(!QFileInfo::exists(unplugged));
    }

    void aFailedBackupKeepsTheOldOnesAndLeavesNoPart()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        const QString media = r.library->mediaPath();
        const auto good = visualis::backUpLibrary(r.library->databasePath(), media, backupDir.path(), 1, kMonday);
        QVERIFY(good.ok());

        const QString unreadable = media + "/ab/locked.mp4";
        QVERIFY(writeFile(unreadable, "can't read me"));
        QVERIFY(QFile::setPermissions(unreadable, QFileDevice::Permissions()));
        const auto failed = visualis::backUpLibrary(r.library->databasePath(), media, backupDir.path(), 1, kMonday.addDays(1));
        QFile::setPermissions(unreadable, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QVERIFY(!failed.ok());
        QVERIFY2(failed.error.contains("locked.mp4"), qPrintable(failed.error));

        const QList<visualis::BackupEntry> kept = visualis::listBackups(backupDir.path());
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept[0].path, good.snapshot);
        const QStringList left = QDir(backupDir.filePath("Visualis Backups")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QCOMPARE(left, QStringList({QFileInfo(good.snapshot).fileName(), "media"}));
    }

    // A backup cut short (the Mac slept, the drive was pulled) leaves parts behind.
    void removesWhatAnInterruptedBackupLeft()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        const QString root = backupDir.filePath("Visualis Backups");
        QVERIFY(writeFile(root + "/2026-12-01 080000.partial/library.sqlite", "half"));
        QVERIFY(writeFile(root + "/media/ab/abcdef.mp4.partial", "half"));
        QVERIFY(visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday).ok());
        QVERIFY(!QFileInfo::exists(root + "/2026-12-01 080000.partial"));
        QVERIFY(!QFileInfo::exists(root + "/media/ab/abcdef.mp4.partial"));
    }

    // Another Visualis (with another library, or on another Mac sharing a synced folder) backing
    // up into the same folder would remove this backup's half-made parts.
    void aFolderAnotherBackupIsUsingIsRefused()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        QVERIFY(QDir().mkpath(backupDir.filePath("Visualis Backups")));
        QLockFile other(backupDir.filePath("Visualis Backups/backup.lock"));
        QVERIFY(other.tryLock(0));
        const auto result = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("another backup", Qt::CaseInsensitive), qPrintable(result.error));
        QVERIFY(visualis::listBackups(backupDir.path()).isEmpty());
    }

    void aStoppedBackupLeavesNothing()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        QVERIFY(writeFile(r.library->mediaPath() + "/ab/abcdef.mp4", "video bytes"));
        const std::atomic_bool stop = true;
        const auto result = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10,
                                                    kMonday, &stop);
        QVERIFY(result.cancelled);
        QVERIFY(!result.ok());
        QCOMPARE(QDir(backupDir.filePath("Visualis Backups")).entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList());
    }

    // The operator keeps editing during a backup: it reads a snapshot and never takes the
    // library's write lock.
    void backsUpWhileTheLibraryIsBeingWritten()
    {
        QTemporaryDir libDir, backupDir, restoreDir;
        auto r = Library::open(libDir.path());
        QVERIFY(r.library->setSetting("church.name", "Grace Church").ok());
        Library::Transaction editing(*r.library, Library::Transaction::Lock::NowOrBusy);
        QVERIFY(editing.ok());
        QVERIFY(r.library->setSetting("church.name", "Not yet saved").ok());

        const auto result = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(editing.commit(), QString());

        QVERIFY(restoreInto(result.snapshot, restoreDir.path()));
        auto restored = Library::open(restoreDir.path());
        QVERIFY2(restored.library, qPrintable(restored.message));
        QCOMPARE(restored.library->setting("church.name"), QStringLiteral("Grace Church"));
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
        // The Mac's clock was wrong at the last backup: a backup "in the future" doesn't stop them forever.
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

    // Back Up Now pressed twice, or the clock set back to an earlier backup's time.
    void twoBackupsWithTheSameTimeAreBothKept()
    {
        QTemporaryDir libDir, backupDir;
        auto r = Library::open(libDir.path());
        const auto first = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday);
        const auto second = visualis::backUpLibrary(r.library->databasePath(), r.library->mediaPath(), backupDir.path(), 10, kMonday);
        QVERIFY2(second.ok(), qPrintable(second.error));
        QVERIFY(first.snapshot != second.snapshot);
        QCOMPARE(visualis::listBackups(backupDir.path()).size(), 2);
    }
};

QTEST_GUILESS_MAIN(BackupTest)
#include "tst_backup.moc"

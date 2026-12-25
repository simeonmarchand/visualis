#include "library/backup.h"
#include "library/library.h"
#include "library/librarybackup.h"
#include "library/songlibrary.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <memory>

#include "otherprogram.h"
#include "testbuild.h"
#include "unreadabletable.h"

// Tests backing up the open library by hand or on a schedule (#350), the way Settings and the
// File menu start it. tst_backup tests what a backup contains.
class LibraryBackupTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QVERIFY(m_dir.isValid());
        QSettings().clear();
        m_folder = m_dir.filePath(QString::number(++m_n));
        m_backups = m_dir.filePath(QString::number(m_n) + "-backups");
        QVERIFY(QDir().mkpath(m_backups));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(m_folder));
        m_backup = std::make_unique<LibraryBackup>(m_songs);
    }

    void cleanup()
    {
        m_backup.reset();
        m_engine.reset();
    }

    void backUpNowBacksUpTheOpenLibrary()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QVERIFY(m_backup->lastBackup().isEmpty());
        QVERIFY(m_backup->backUpNow());
        QVERIFY(m_backup->running());
        QTRY_VERIFY(!m_backup->running());
        QVERIFY2(!m_backup->failed(), qPrintable(m_backup->report()));
        QCOMPARE(m_backup->report(), QStringLiteral("Backed up. No new media to copy."));
        QCOMPARE(backups(m_backups), 1);
        QVERIFY(!m_backup->lastBackup().isEmpty());
    }

    void nothingStartsWithoutAFolder()
    {
        QVERIFY(!m_backup->canBackUp());
        QVERIFY(!m_backup->backUpNow());
        QVERIFY(!m_backup->running());
    }

    void aSecondBackupWaitsForTheFirst()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QVERIFY(m_backup->backUpNow());
        QVERIFY(!m_backup->canBackUp());
        QVERIFY(!m_backup->backUpNow());
        QTRY_VERIFY(!m_backup->running());
        QCOMPARE(backups(m_backups), 1);
    }

    // Reading the last backup's time from the folder is not a backup, so Back Up Now stays
    // available during the read.
    void readingTheFolderIsntBackingUp()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QVERIFY(m_backup->checking());
        QVERIFY(!m_backup->running());
        QVERIFY(m_backup->canBackUp());
        QTRY_VERIFY(!m_backup->checking());
    }

    // The operator chose a folder on a drive that was then unplugged.
    void aFailedBackupIsReported()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QVERIFY(QDir(m_backups).removeRecursively());
        QVERIFY(m_backup->backUpNow());
        QTRY_VERIFY(!m_backup->running());
        QVERIFY(m_backup->failed());
        QVERIFY2(m_backup->report().contains("plug the drive in"), qPrintable(m_backup->report()));
    }

    // #610. Waiting doesn't help when a library can't be read, so the report doesn't say to try again.
    void aLibraryThatCantBeReadIsReportedAsThat()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        m_backup->backUpNow();   // refused at once, or after the folder has been read
        QTRY_VERIFY(m_backup->failed());
        QVERIFY2(m_backup->report().startsWith("The backup couldn't start: ")
                     && !m_backup->report().contains("ry again"), qPrintable(m_backup->report()));
    }

    // #610. A scheduled backup that can't run says so once, not at every check. The report goes once the
    // library can be read again. A lock isn't reported, because the next check may work.
    void aScheduleThatCantRunSaysSoOnce()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QVERIFY(!m_backup->checkSchedule());
        QCOMPARE(m_backup->report(), QString());   // no schedule

        m_backup->setSchedule("daily");
        QSignalSpy changed(m_backup.get(), &LibraryBackup::reportChanged);
        QVERIFY(!m_backup->checkSchedule());
        QVERIFY(!m_backup->checkSchedule());
        QCOMPARE(changed.count(), 1);
        QVERIFY(m_backup->failed());
        QVERIFY2(m_backup->report().startsWith("Scheduled backups can't run: "), qPrintable(m_backup->report()));

        // Another folder doesn't help, so the message stays. It goes with the schedule.
        const QString elsewhere = m_backups + "-2";
        QVERIFY(QDir().mkpath(elsewhere));
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(elsewhere)));
        QVERIFY2(m_backup->report().startsWith("Scheduled backups can't run: "), qPrintable(m_backup->report()));
        m_backup->setSchedule("off");
        QCOMPARE(m_backup->report(), QString());
        m_backup->setSchedule("daily");
        QVERIFY(!m_backup->checkSchedule());
        QVERIFY(m_backup->failed());
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));

        QVERIFY(settings.restore());
        QVERIFY(m_backup->checkSchedule());
        QVERIFY(!m_backup->failed());
        QTRY_COMPARE(backups(m_backups), 1);
        QTRY_VERIFY(!m_backup->running());

        QVERIFY(useRollbackJournal(*m_songs->library()));
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QVERIFY(QSqlQuery(m_songs->library()->database()).exec("PRAGMA busy_timeout = 0"));   // the read waits
        QVERIFY(!m_backup->checkSchedule());
        QVERIFY(!m_backup->failed());
    }

    // The church picks another folder while a backup runs. What Visualis shows afterward describes
    // the new folder.
    void aFolderChosenDuringABackupIsTheOneShown()
    {
        const QString other = m_dir.filePath(QString::number(m_n) + "-other");
        QVERIFY(QDir().mkpath(other));
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(m_backup->backUpNow());
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(other)));
        QTRY_VERIFY(!m_backup->running() && !m_backup->checking());
        QCOMPARE(backups(m_backups), 1);
        QVERIFY(m_backup->lastBackup().isEmpty());
        QVERIFY(m_backup->report().isEmpty());
    }

    void theSettingsAreThisMacs()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        m_backup->setSchedule("weekly");
        m_backup->setKeep(4);
        LibraryBackup again(m_songs);
        QCOMPARE(again.folder(), m_backups);
        QCOMPARE(again.schedule(), QStringLiteral("weekly"));
        QCOMPARE(again.keep(), 4);
        QTRY_VERIFY(!again.checking() && !again.running() && !m_backup->checking() && !m_backup->running());
    }

    void theFolderMustExist()
    {
        QVERIFY(!m_backup->setFolder(QUrl::fromLocalFile(m_dir.filePath("nowhere"))));
        QVERIFY(m_backup->folder().isEmpty());
    }

    void aScheduledBackupRunsWhenDue()
    {
        m_backup->setSchedule("daily");
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_COMPARE(backups(m_backups), 1);
        QTRY_VERIFY(!m_backup->running());

        // A backup just ran, so the next one isn't due yet.
        QVERIFY(m_backup->checkSchedule());
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(!m_backup->running());
        QCOMPARE(backups(m_backups), 1);
    }

    // When Visualis opens, the first check runs without waiting for the 15-minute timer.
    void aDueBackupRunsSoonAfterOpening()
    {
        m_backup->setSchedule("daily");
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_COMPARE(backups(m_backups), 1);
        QTRY_VERIFY(!m_backup->running());
        QVERIFY(QDir(m_backups + "/Visualis Backups").removeRecursively());

        LibraryBackup opened(m_songs);
        QTRY_COMPARE(backups(m_backups), 1);
        QTRY_VERIFY(!opened.running());
    }

    // In the app the singleton exists before the library opens (the menu bar uses it), so
    // opening a library must start the check.
    void openingALibraryChecksAtOnce()
    {
        m_backup->setSchedule("daily");
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_COMPARE(backups(m_backups), 1);
        QTRY_VERIFY(!m_backup->running() && !m_backup->checking());

        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(m_n) + "-second")));
        QTRY_COMPARE(backups(m_backups), 1);   // the second library's own
        QTRY_VERIFY(!m_backup->running() && !m_backup->checking());
        QVERIFY(!m_backup->lastBackup().isEmpty());
    }

    // The Mac's clock was ahead at an earlier backup. That backup doesn't count as the last one,
    // or every 15-minute check would back up again.
    void aBackupDatedInTheFutureDoesntRepeatTheSchedule()
    {
        const visualis::BackupSource source{m_songs->library()->databasePath(), m_songs->library()->mediaPath(),
                                            visualis::backupLibraryId(*m_songs->library())};
        QVERIFY(visualis::backUpLibrary(source, m_backups, 10, QDateTime::currentDateTimeUtc().addYears(1)).ok());
        m_backup->setSchedule("daily");
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_COMPARE(backups(m_backups), 2);
        QTRY_VERIFY(!m_backup->running() && !m_backup->checking());

        QVERIFY(m_backup->checkSchedule());
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(!m_backup->running());
        QCOMPARE(backups(m_backups), 2);
    }

    // Another library opens: what Settings shows about the last one goes.
    void openingALibraryClearsTheLastOnesReport()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(m_backup->backUpNow());
        QTRY_VERIFY(!m_backup->running());
        QVERIFY(!m_backup->report().isEmpty());

        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(m_n) + "-second")));
        QVERIFY(m_backup->report().isEmpty());
        QVERIFY(m_backup->lastBackup().isEmpty());
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(m_backup->lastBackup().isEmpty());
    }

    // A backup that fails while another library opens is still reported, naming its library:
    // otherwise the church would never hear of it.
    void aBackupThatFailsAsAnotherLibraryOpensIsReported()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(QDir(m_backups).removeRecursively());
        QVERIFY(m_backup->backUpNow());
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(m_n) + "-second")));
        QTRY_VERIFY(!m_backup->running() && !m_backup->checking());
        QVERIFY(m_backup->failed());
        QVERIFY2(m_backup->report().contains(QDir::toNativeSeparators(m_folder)), qPrintable(m_backup->report()));
    }

    // A backup folder Visualis can't read stops old media being cleaned up: the report says
    // which, so the church can deal with it before the drive fills.
    void blockedCleanupIsReported()
    {
        QVERIFY(QDir().mkpath(m_backups + "/Visualis Backups/2020-01-01 000000"));
        QFile damaged(m_backups + "/Visualis Backups/2020-01-01 000000/manifest.json");
        QVERIFY(damaged.open(QIODevice::WriteOnly) && damaged.write("{") == 1);
        damaged.close();
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QVERIFY(m_backup->backUpNow());
        QTRY_VERIFY(!m_backup->running());
        QVERIFY(!m_backup->failed());
        QVERIFY2(m_backup->report().contains("2020-01-01 000000"), qPrintable(m_backup->report()));
    }

    void aScheduledBackupWaitsWhileAServiceIsLive()
    {
        bool live = true;
        m_backup->setLiveCheck([&live] { return live; });
        m_backup->setSchedule("daily");
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(!m_backup->running());
        QCOMPARE(backups(m_backups), 0);

        live = false;
        QVERIFY(m_backup->checkSchedule());
        QTRY_COMPARE(backups(m_backups), 1);
        QTRY_VERIFY(!m_backup->running());
    }

    void noScheduleNoBackup()
    {
        QCOMPARE(m_backup->schedule(), QStringLiteral("off"));
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(!m_backup->running());
        QCOMPARE(backups(m_backups), 0);
    }

    // A second Mac restores the church's library from its backups (#351).
    void theFolderListsEveryLibrarysBackups()
    {
        QTemporaryDir other;
        auto opened = visualis::Library::open(other.path());
        QVERIFY(opened.library);
        const visualis::BackupSource source{opened.library->databasePath(), opened.library->mediaPath(), "another-library"};
        QVERIFY(visualis::backUpLibrary(source, m_backups, 10, QDateTime::currentDateTimeUtc().addDays(-7)).ok());

        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        QCOMPARE(m_backup->backups().size(), 1);
        QVERIFY(!m_backup->backups()[0].toMap().value("thisLibrary").toBool());
        QVERIFY(m_backup->lastBackup().isEmpty());   // it's another library's

        QVERIFY(m_backup->backUpNow());
        QTRY_VERIFY(!m_backup->running());
        QCOMPARE(m_backup->backups().size(), 2);
        const QVariantMap newest = m_backup->backups()[0].toMap();
        QVERIFY(newest.value("thisLibrary").toBool());
        QVERIFY(!newest.value("beforeRestore").toBool());
        QVERIFY(QFileInfo(newest.value("path").toString()).isDir());
        QVERIFY(!newest.value("created").toString().isEmpty());
    }

    // A restore holds backups, so none starts while it reads the backup folder or replaces the
    // library.
    void aHeldBackupDoesntStart()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        m_backup->setHeld(true);
        QVERIFY(!m_backup->canBackUp());
        QVERIFY(!m_backup->backUpNow());
        QVERIFY(!m_backup->checkSchedule());

        m_backup->setHeld(false);
        QVERIFY(m_backup->canBackUp());
        QVERIFY(m_backup->checking());   // it caught up at once
        QTRY_VERIFY(!m_backup->checking());
    }

private:
    int backups(const QString &folder)
    {
        return int(visualis::listBackups(folder, visualis::backupLibraryId(*m_songs->library())).size());
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_folder;
    QString m_backups;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    std::unique_ptr<LibraryBackup> m_backup;
};

QTEST_MAIN(LibraryBackupTest)
#include "tst_librarybackup.moc"

#include "library/backup.h"
#include "library/librarybackup.h"
#include "library/songlibrary.h"

#include <QDir>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <memory>

// Backing up the open library by hand or on a schedule (#350), as Settings and the File menu
// drive it. What a backup holds is tested in tst_backup.
class LibraryBackupTest : public QObject
{
    Q_OBJECT

private slots:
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
        QCOMPARE(visualis::listBackups(m_backups).size(), 1);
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
    }

    // An unplugged drive: the folder was chosen, then went away.
    void aFailedBackupIsReported()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QVERIFY(QDir(m_backups).removeRecursively());
        QVERIFY(m_backup->backUpNow());
        QTRY_VERIFY(!m_backup->running());
        QVERIFY(m_backup->failed());
        QVERIFY2(m_backup->report().contains("plug the drive in"), qPrintable(m_backup->report()));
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
    }

    void theFolderMustExist()
    {
        QVERIFY(!m_backup->setFolder(QUrl::fromLocalFile(m_dir.filePath("nowhere"))));
        QVERIFY(m_backup->folder().isEmpty());
    }

    void aScheduledBackupRunsWhenDue()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        m_backup->setSchedule("daily");
        QVERIFY(m_backup->checkSchedule());
        QTRY_VERIFY(!m_backup->running());
        QCOMPARE(visualis::listBackups(m_backups).size(), 1);

        // Just backed up: not due again yet.
        QVERIFY(m_backup->checkSchedule());
        QTRY_VERIFY(!m_backup->running());
        QCOMPARE(visualis::listBackups(m_backups).size(), 1);
    }

    void aScheduledBackupWaitsWhileAServiceIsLive()
    {
        bool live = true;
        m_backup->setLiveCheck([&live] { return live; });
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        m_backup->setSchedule("daily");
        QVERIFY(!m_backup->checkSchedule());
        QVERIFY(!m_backup->running());

        live = false;
        QVERIFY(m_backup->checkSchedule());
        QTRY_VERIFY(!m_backup->running());
        QCOMPARE(visualis::listBackups(m_backups).size(), 1);
    }

    void noScheduleNoBackup()
    {
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QCOMPARE(m_backup->schedule(), QStringLiteral("off"));
        QVERIFY(!m_backup->checkSchedule());
    }

private:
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

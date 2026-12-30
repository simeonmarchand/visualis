#include "library/backup.h"
#include "library/library.h"
#include "library/librarybackup.h"
#include "library/libraryrestore.h"
#include "library/songeditor.h"
#include "library/songlibrary.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>
#include <QtTest>

#include <algorithm>
#include <memory>

#include "otherprogram.h"
#include "quickitems.h"
#include "testbuild.h"

// Tests restoring the open library from a backup (#351), the way the Backup pane of Settings
// starts it. tst_restore tests what a restore copies and replaces.
class LibraryRestoreTest : public QObject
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
        QVERIFY(m_backup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!m_backup->checking());
        m_restore = std::make_unique<LibraryRestore>(m_songs, m_backup.get());
        m_restore->setLiveCheck([this] { return m_live; });
        m_live = false;
    }

    void cleanup()
    {
        m_restore.reset();
        m_backup.reset();
        m_engine.reset();
    }

    void inspectingAsksToConfirmWhatWillBeReplaced()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace", "Be Thou My Vision"});
        QVERIFY(m_songs->createFromPaste("This Mac's song", "Some lyrics"));
        QVERIFY(m_restore->canRestore());

        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());
        const QString confirmation = m_restore->confirmation();
        QVERIFY2(confirmation.contains("another library"), qPrintable(confirmation));
        QVERIFY2(confirmation.contains("2 songs"), qPrintable(confirmation));
        QVERIFY2(confirmation.contains("1 song,"), qPrintable(confirmation));
        QVERIFY2(confirmation.contains("backs up this library first"), qPrintable(confirmation));

        m_restore->cancel();
        QVERIFY(m_restore->confirmation().isEmpty());
        QVERIFY(!m_restore->restore());
    }

    // #614. If the operator has left when the Backup pane has a question to ask, the pane cancels the restore.
    void cancellingUnaskedSaysThatNothingWasRestored()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        connect(m_restore.get(), &LibraryRestore::confirmationChanged, this, [this] { m_restore->cancelUnasked(); });
        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->running());
        QVERIFY(m_restore->confirmation().isEmpty());
        QVERIFY2(m_restore->report().contains("Nothing was restored"), qPrintable(m_restore->report()));
        QVERIFY(!m_restore->failed());
        QVERIFY(m_restore->canRestore());
    }

    void restoringReplacesTheOpenLibrary()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        QVERIFY(m_songs->createFromPaste("This Mac's song", "Some lyrics"));
        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());

        QVERIFY(m_restore->restore());
        QVERIFY(m_restore->running());
        QVERIFY(!m_backup->canBackUp());
        QTRY_VERIFY(!m_restore->running());
        QVERIFY2(!m_restore->failed(), qPrintable(m_restore->report()));
        QVERIFY(m_songs->library());
        QCOMPARE(titles(), QStringList{"Amazing Grace"});
        QVERIFY2(m_restore->report().contains("Restored"), qPrintable(m_restore->report()));

        // The library as it was before the restore gets its own backup, so the restore can be
        // undone.
        QTRY_VERIFY(!m_backup->checking());
        QTRY_VERIFY(std::any_of(m_backup->backups().begin(), m_backup->backups().end(),
                                [](const QVariant &b) { return b.toMap().value("beforeRestore").toBool(); }));
    }

    void aBackupFromANewerVisualisIsRefusedBeforeConfirming()
    {
        std::vector<visualis::Migration> newer = visualis::Library::migrations();
        newer.push_back({visualis::Library::latestVersion() + 1, {"CREATE TABLE from_the_future (x)"}});
        const QString backup = backUpAnotherLibrary({}, newer);

        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(m_restore->failed());
        QVERIFY2(m_restore->report().contains("newer Visualis"), qPrintable(m_restore->report()));
        QVERIFY(m_restore->confirmation().isEmpty());
    }

    void nothingIsRestoredWhileAServiceIsLive()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());

        m_live = true;
        QVERIFY(!m_restore->restore());
        QVERIFY(m_restore->failed());
        QVERIFY2(m_restore->report().contains("live"), qPrintable(m_restore->report()));
        QVERIFY(m_restore->confirmation().isEmpty());
        QVERIFY(!m_restore->inspect(backup));
    }

    // The copy can take minutes. If a service goes live meanwhile, the restore stops before it
    // closes the library.
    void aServiceGoingLiveDuringTheCopyStopsTheRestore()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        QVERIFY(m_songs->createFromPaste("This Mac's song", "Some lyrics"));
        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());

        QVERIFY(m_restore->restore());
        m_live = true;
        QTRY_VERIFY(!m_restore->running());
        QVERIFY(m_restore->failed());
        QVERIFY2(m_restore->report().contains("live"), qPrintable(m_restore->report()));
        QCOMPARE(titles(), QStringList{"This Mac's song"});
        QVERIFY(!QFileInfo::exists(m_folder + "/restore.partial"));
        QVERIFY(m_backup->canBackUp());
    }

    // A scheduled backup can start while the confirmation is open. Pressing Restore then reports
    // why nothing happened.
    void aBackupStartedDuringTheConfirmationIsReported()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());
        QVERIFY(m_backup->backUpNow());

        QVERIFY(!m_restore->restore());
        QVERIFY(m_restore->failed());
        QVERIFY2(m_restore->report().contains("backup started"), qPrintable(m_restore->report()));
        QVERIFY(m_restore->confirmation().isEmpty());
        QTRY_VERIFY(!m_backup->running());
    }

    // An edit the song editor holds because another program has the library busy would be lost
    // when the library closes, and missing from the backup made before the restore.
    void anEditTheBusyLibraryHoldsStopsTheRestore()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        QVERIFY(m_songs->createFromPaste("This Mac's song", "Verse 1\nSome lyrics\n"));
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        std::unique_ptr<SongEditor> editor(qobject_cast<SongEditor *>(component.create()));
        QVERIFY2(editor, qPrintable(component.errorString()));
        editor->setSongId(m_songs->selectedId());
        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());

        OtherProgram program(m_folder);
        QVERIFY(program.holdWriteLock());
        editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QVERIFY(m_restore->restore());
        QTRY_VERIFY(!m_restore->running());
        QVERIFY(m_restore->failed());
        QVERIFY2(m_restore->report().contains("This Mac's song"), qPrintable(m_restore->report()));
        QCOMPARE(titles(), QStringList{"This Mac's song"});
        QVERIFY(program.releaseLock());
    }

    void noRestoreWhileABackupRuns()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        QVERIFY(m_backup->backUpNow());
        QVERIFY(!m_restore->canRestore());
        QVERIFY(!m_restore->inspect(backup));
        QTRY_VERIFY(!m_backup->running());
        QTRY_VERIFY(m_restore->canRestore());
    }

    // A corrupt library couldn't be opened, which is when a church needs its backups most (#536).
    void corruptLibraryListsBackupsAndRestoresByMovingDatabaseAside()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace", "Be Thou My Vision"});
        m_songs->closeLibrary();
        const QString db = visualis::Library::databasePath(m_folder);
        {
            QFile f(db);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("corrupt bytes");
        }
        {
            QFile wal(db + "-wal");
            QVERIFY(wal.open(QIODevice::WriteOnly | QIODevice::Truncate));
            wal.write("corrupt wal");
        }

        QVERIFY(!m_songs->openLibrary(m_folder));
        QVERIFY(!m_songs->library());
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::Corrupt);
        QCOMPARE(m_songs->attemptedFolder(), m_folder);
        QVERIFY(!m_songs->error().isEmpty());

        // Settings > Backup still lists the folder's backups and allows restoring.
        QTRY_VERIFY(!m_backup->checking());
        QCOMPARE(m_backup->backups().size(), 1);
        QVERIFY(!m_backup->canBackUp());
        QVERIFY(m_restore->canRestore());

        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());
        const QString confirmation = m_restore->confirmation();
        QVERIFY2(confirmation.contains("couldn't be opened"), qPrintable(confirmation));
        QVERIFY2(confirmation.contains("moves the unopenable database aside"), qPrintable(confirmation));
        QVERIFY2(!confirmation.contains("backs up this library first"), qPrintable(confirmation));

        QVERIFY(m_restore->restore());
        QTRY_VERIFY(!m_restore->running());
        QVERIFY2(!m_restore->failed(), qPrintable(m_restore->report()));
        QVERIFY(m_songs->library());
        QVERIFY(m_songs->error().isEmpty());
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::None);
        QCOMPARE(titles(), QStringList({"Amazing Grace", "Be Thou My Vision"}));
        QVERIFY2(m_restore->report().contains("library.sqlite.before-restore-"), qPrintable(m_restore->report()));

        const QStringList moved = QDir(m_folder).entryList({"library.sqlite.before-restore-*"}, QDir::Files);
        QVERIFY2(moved.size() >= 1, qPrintable(moved.join(", ")));
        const auto mainAside = std::find_if(moved.cbegin(), moved.cend(),
                                            [](const QString &name) { return !name.endsWith("-wal") && !name.endsWith("-shm"); });
        QVERIFY(mainAside != moved.cend());
        QFile kept(QDir(m_folder).filePath(*mainAside));
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArray("corrupt bytes"));
    }

    // A library opened with a newer Visualis can also be restored from an older backup (#536).
    void tooNewLibraryCanBeRestored()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        m_songs->closeLibrary();
        std::vector<visualis::Migration> newer = visualis::Library::migrations();
        newer.push_back({visualis::Library::latestVersion() + 1, {"CREATE TABLE from_the_future (x)"}});
        {
            auto opened = visualis::Library::open(m_folder, newer);
            QVERIFY2(opened.library, qPrintable(opened.message));
        }

        QVERIFY(!m_songs->openLibrary(m_folder));
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::TooNew);
        QVERIFY(m_restore->canRestore());

        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());
        QVERIFY(m_restore->restore());
        QTRY_VERIFY(!m_restore->running());
        QVERIFY2(!m_restore->failed(), qPrintable(m_restore->report()));
        QVERIFY(m_songs->library());
        QCOMPARE(titles(), QStringList{"Amazing Grace"});
    }

    // A library open in another Visualis process must not be overwritten (#536).
    void inUseLibraryCannotBeRestored()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        m_songs->closeLibrary();
        auto otherProcess = visualis::Library::open(m_folder);
        QVERIFY2(otherProcess.library, qPrintable(otherProcess.message));

        QVERIFY(!m_songs->openLibrary(m_folder));
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::InUse);
        QVERIFY(!m_restore->canRestore());
        QVERIFY(!m_restore->inspect(backup));
    }

    // Non-recoverable open failures (NotALibrary, NotADirectory, or closed) do not enable restore (#536).
    void nonRecoverableFailuresAndClosedLibraryCannotBeRestored()
    {
        m_songs->closeLibrary();
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::None);
        QVERIFY(!m_restore->canRestore());

        // NotADirectory: path is a regular file.
        const QString filePath = m_dir.filePath(QString::number(m_n) + "-file");
        {
            QFile f(filePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("not a folder");
        }
        QVERIFY(!m_songs->openLibrary(filePath));
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::NotADirectory);
        QVERIFY(!m_restore->canRestore());

        // NotALibrary: valid SQLite database not created by Visualis.
        const QString foreignDir = m_dir.filePath(QString::number(m_n) + "-foreign");
        QVERIFY(QDir().mkpath(foreignDir));
        const QString connName = QStringLiteral("foreign-db-%1").arg(m_n);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connName);
            db.setDatabaseName(visualis::Library::databasePath(foreignDir));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TABLE other_app (id INTEGER)"));
        }
        QSqlDatabase::removeDatabase(connName);
        QVERIFY(!m_songs->openLibrary(foreignDir));
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::NotALibrary);
        QVERIFY(!m_restore->canRestore());
    }

    // If finishRestoreUnopenable fails (e.g. a transient lock), Restore stays enabled and
    // SongLibrary keeps the original Corrupt error instead of re-probing on the GUI thread (#536).
    void transientLockFailureDuringUnopenableRestoreKeepsRestoreAvailable()
    {
        const QString backup = backUpAnotherLibrary({"Amazing Grace"});
        m_songs->closeLibrary();
        {
            QFile f(visualis::Library::databasePath(m_folder));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("corrupt bytes");
        }
        QVERIFY(!m_songs->openLibrary(m_folder));
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::Corrupt);
        QVERIFY(m_restore->canRestore());

        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());

        QString lockWhy;
        std::unique_ptr<QLockFile> lock = visualis::Library::lock(m_folder, &lockWhy);
        QVERIFY2(lock, qPrintable(lockWhy));

        QVERIFY(m_restore->restore());
        QTRY_VERIFY(!m_restore->running());
        QVERIFY(m_restore->failed());
        QVERIFY2(m_restore->report().contains("open in"), qPrintable(m_restore->report()));
        QCOMPARE(m_songs->openError(), visualis::Library::OpenError::Corrupt);
        QVERIFY(m_restore->canRestore());

        // Once the other process releases the lock, retrying restore succeeds cleanly.
        lock.reset();
        QVERIFY(m_restore->inspect(backup));
        QTRY_VERIFY(!m_restore->confirmation().isEmpty());
        QVERIFY(m_restore->restore());
        QTRY_VERIFY(!m_restore->running());
        QVERIFY2(!m_restore->failed(), qPrintable(m_restore->report()));
        QVERIFY(m_songs->library());
        QCOMPARE(titles(), QStringList{"Amazing Grace"});
    }

    // With a scheduled backup enabled and no library open, listing backups still works without
    // starting a backup (#536).
    void scheduledBackupDoesNotStartWhenLibraryFailedToOpen()
    {
        QVERIFY(!backUpAnotherLibrary({"Amazing Grace"}).isEmpty());
        m_backup->setSchedule("daily");
        m_songs->closeLibrary();
        {
            QFile f(visualis::Library::databasePath(m_folder));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("corrupt bytes");
        }
        QVERIFY(!m_songs->openLibrary(m_folder));
        QTRY_VERIFY(!m_backup->checking());
        QVERIFY(!m_backup->running());
        QVERIFY(!m_backup->failed());
        QCOMPARE(m_backup->backups().size(), 1);
    }

    // UI smoke test: BackupPane enables Restore… and starts inspect() when the library is corrupt (#536).
    void backupPaneRestoreButtonWorksWhenLibraryFailedToOpen()
    {
        QVERIFY(!backUpAnotherLibrary({"Amazing Grace"}).isEmpty());
        auto *qmlBackup = m_engine->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup");
        auto *qmlRestore = m_engine->singletonInstance<LibraryRestore *>("Visualis.Ui", "LibraryRestore");
        QVERIFY(qmlBackup && qmlRestore);
        QVERIFY(qmlBackup->setFolder(QUrl::fromLocalFile(m_backups)));
        QTRY_VERIFY(!qmlBackup->checking());

        m_songs->closeLibrary();
        {
            QFile f(visualis::Library::databasePath(m_folder));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("damaged");
        }
        QVERIFY(!m_songs->openLibrary(m_folder));
        QTRY_VERIFY(!qmlBackup->checking());
        QTRY_COMPARE(qmlBackup->backups().size(), 1);

        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\nimport Visualis.Ui\nWindow { width: 640; height: 480; visible: true; BackupPane { anchors.fill: parent } }", {});
        std::unique_ptr<QQuickWindow> window(qobject_cast<QQuickWindow *>(component.create()));
        QVERIFY2(window, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowActive(window.get()));   // the pane asks only while its window is in front

        QQuickItem *button = nullptr;
        QTRY_VERIFY((button = findItem(window->contentItem(), QStringLiteral("restoreBackup0"))) != nullptr);
        QTRY_VERIFY(button->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(button, "click"));
        QTRY_VERIFY(!qmlRestore->confirmation().isEmpty());
        qmlRestore->cancel();
    }

private:
    // Backs up a library with these songs into the backup folder, as another Mac would. Returns
    // the backup's folder.
    QString backUpAnotherLibrary(const QStringList &songs,
                                 const std::vector<visualis::Migration> &migrations = visualis::Library::migrations())
    {
        QTemporaryDir other;
        auto opened = visualis::Library::open(other.path(), migrations);
        if (!opened.library)
            return {};
        for (const QString &title : songs) {
            QSqlQuery q(opened.library->database());
            q.prepare("INSERT INTO song (id, title, created_at, updated_at) VALUES (?, ?, '', '')");
            q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
            q.addBindValue(title);
            if (!q.exec())
                return {};
        }
        const visualis::BackupSource source{opened.library->databasePath(), opened.library->mediaPath(), "another-library"};
        return visualis::backUpLibrary(source, m_backups, 10, QDateTime::currentDateTimeUtc().addDays(-7)).snapshot;
    }

    QStringList titles() const
    {
        QStringList out;
        for (const QVariant &song : m_songs->songs())
            out << song.toMap().value("title").toString();
        return out;
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_folder;
    QString m_backups;
    bool m_live = false;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    std::unique_ptr<LibraryBackup> m_backup;
    std::unique_ptr<LibraryRestore> m_restore;
};

QTEST_MAIN(LibraryRestoreTest)
#include "tst_libraryrestore.moc"

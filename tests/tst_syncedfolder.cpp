#include "library/syncedfolder.h"
#include "library/syncedfolderwarning.h"
#include "library/librarylocation.h"
#include "operatorharness.h"
#include "testbuild.h"

#include <QFile>
#include <QMutex>
#include <QQmlComponent>
#include <QSettings>
#include <QtTest>

#include <memory>

namespace {

// Replaces the macOS check. It says which folders a cloud service syncs.
class FakeSync
{
public:
    static SyncedFolderWarning::Check check(const std::shared_ptr<FakeSync> &self)
    {
        return [self](const QString &folder) { return self->answer(folder); };
    }
    void sync(const QString &folder, SyncService service)
    {
        QMutexLocker lock(&m_mutex);
        m_synced[folder] = service;
    }

    QString hangOn;                         // a check of this folder waits; set it before the check starts
    std::atomic_bool release = false;       // ends that wait
    std::atomic_int hanging = 0;
    std::atomic_int answered = 0;
    std::atomic_bool onGuiThread = false;   // a check ran on the GUI thread

private:
    SyncService answer(const QString &folder)
    {
        if (QThread::isMainThread())
            onGuiThread = true;
        if (folder == hangOn) {
            ++hanging;
            while (!release)
                QThread::msleep(2);
            --hanging;
        }
        ++answered;
        QMutexLocker lock(&m_mutex);
        return m_synced.value(folder, SyncService::None);
    }

    QMutex m_mutex;
    QHash<QString, SyncService> m_synced;
};

} // namespace

// Visualis warns when the library is in a folder that iCloud or another cloud service syncs (#630).
class SyncedFolderTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QSettings().clear();
        QVERIFY(initHarness());
        m_sync = std::make_shared<FakeSync>();
        m_isLive = false;
    }
    void cleanup()
    {
        m_sync->release = true;
        QTRY_COMPARE(m_sync->hanging.load(), 0);
        QVERIFY(!m_sync->onGuiThread);
        m_warning.reset();
        m_engine.reset();
    }

    // The folders are in a temporary home folder, so iCloud syncs none of them. The tests depend only on where
    // the folders are.
    void whichServiceSyncsAFolder_data()
    {
        QTest::addColumn<QString>("folder");
        QTest::addColumn<QString>("linkTo");   // when set, `folder` is a link to this folder
        QTest::addColumn<SyncService>("service");
        QTest::newRow("home folder") << "Visualis" << "" << SyncService::None;
        QTest::newRow("Documents that iCloud doesn't sync") << "Documents/Visualis" << "" << SyncService::None;
        QTest::newRow("iCloud Drive") << "Library/Mobile Documents/com~apple~CloudDocs/Visualis" << "" << SyncService::ICloud;
        QTest::newRow("Dropbox") << "Library/CloudStorage/Dropbox/Visualis" << "" << SyncService::Other;
        QTest::newRow("a name that only starts the same") << "Library/CloudStorage Old/Visualis" << "" << SyncService::None;
        QTest::newRow("link into iCloud Drive")
            << "Visualis" << "Library/Mobile Documents/com~apple~CloudDocs/Visualis" << SyncService::ICloud;
        QTest::newRow("link into Dropbox") << "Visualis" << "Library/CloudStorage/Dropbox/Visualis" << SyncService::Other;
        QTest::newRow("link out of Dropbox") << "Library/CloudStorage/Dropbox/Visualis" << "Elsewhere" << SyncService::None;
    }
    void whichServiceSyncsAFolder()
    {
#ifndef Q_OS_MACOS
        QSKIP("Only macOS has these folders.");
#endif
        QFETCH(QString, folder);
        QFETCH(QString, linkTo);
        QFETCH(SyncService, service);
        QTemporaryDir home;
        const QDir dir(home.path());
        QVERIFY(dir.mkpath(linkTo.isEmpty() ? folder : linkTo));
        if (!linkTo.isEmpty()) {
            QVERIFY(dir.mkpath(QFileInfo(folder).path()));
            QVERIFY(QFile::link(dir.filePath(linkTo), dir.filePath(folder)));
        }
        QCOMPARE(syncServiceOf(dir.filePath(folder), home.path()), service);
    }

    void aLibraryThatIsntSyncedGetsNoWarning()
    {
        watch();
        QTRY_COMPARE(m_sync->answered.load(), 1);
        QTest::qWait(50);
        QCOMPARE(m_warning->text(), QString());
        QVERIFY(!m_warning->bannerVisible());
    }

    void aSyncedLibraryGetsAWarning_data()
    {
        QTest::addColumn<SyncService>("service");
        QTest::addColumn<QString>("named");
        QTest::newRow("iCloud") << SyncService::ICloud << "iCloud syncs";
        QTest::newRow("another service") << SyncService::Other << "A cloud service syncs";
    }
    void aSyncedLibraryGetsAWarning()
    {
        QFETCH(SyncService, service);
        QFETCH(QString, named);
        m_sync->sync(m_songs->folder(), service);
        watch();
        QTRY_VERIFY(m_warning->bannerVisible());
        for (const QString &part : {named, QString("disappear"), QString("damaged"), QString("Finder")})
            QVERIFY2(m_warning->text().contains(part), qPrintable(m_warning->text()));
        // Settings already shows the folder above the text. The banner doesn't, so its text names the folder.
        QVERIFY2(!m_warning->text().contains(m_songs->folder()), qPrintable(m_warning->text()));
        QVERIFY2(m_warning->textWithFolder().contains(m_songs->folder()), qPrintable(m_warning->textWithFolder()));
        QVERIFY2(m_warning->textWithFolder().contains(m_warning->text()), qPrintable(m_warning->textWithFolder()));
    }

    // A dismissed banner stays hidden for that folder after a restart. It still appears for other folders.
    void aDismissedBannerStaysAwayForThatFolder()
    {
        const QString first = m_songs->folder(), second = m_dir.filePath("second" + QString::number(m_libraries));
        m_sync->sync(first, SyncService::ICloud);
        m_sync->sync(second, SyncService::ICloud);
        watch();
        QTRY_VERIFY(m_warning->bannerVisible());
        m_warning->dismiss();
        QVERIFY(!m_warning->bannerVisible());
        QVERIFY(!m_warning->text().isEmpty());

        watch();   // as after a restart
        QTRY_VERIFY(!m_warning->text().isEmpty());
        QVERIFY(!m_warning->bannerVisible());

        QVERIFY(m_songs->openLibrary(second));
        QTRY_VERIFY(m_warning->bannerVisible());
    }

    // The banner moves the panes, so it doesn't appear during a service or right after one. Visualis tries
    // again at the next launch.
    void noBannerInASessionThatWasLiveWhenTheAnswerCame()
    {
        m_sync->sync(m_songs->folder(), SyncService::ICloud);
        m_isLive = true;
        watch();
        QTRY_VERIFY(!m_warning->text().isEmpty());   // Settings says it at once
        QVERIFY(!m_warning->bannerVisible());
        m_isLive = false;
        QTest::qWait(50);
        QVERIFY(!m_warning->bannerVisible());

        watch();   // as after a restart
        QTRY_VERIFY(m_warning->bannerVisible());
    }

    // Hiding the banner would move the panes too, just as showing it does.
    void aBannerThatIsUpStaysWhenAServiceGoesLive()
    {
        m_sync->sync(m_songs->folder(), SyncService::ICloud);
        watch();
        QTRY_VERIFY(m_warning->bannerVisible());
        m_isLive = true;
        QTest::qWait(50);
        QVERIFY(m_warning->bannerVisible());
    }

    // On a bad network the check can hang for minutes. Opening another library doesn't wait for it, and
    // Visualis doesn't use its late answer for the new library.
    void aLateAnswerAboutAnotherLibraryIsDropped()
    {
        const QString first = m_songs->folder();
        m_sync->sync(first, SyncService::ICloud);
        m_sync->hangOn = first;
        watch();
        QTRY_COMPARE(m_sync->hanging.load(), 1);

        QVERIFY(m_songs->openLibrary(m_dir.filePath("another" + QString::number(m_libraries))));
        QTRY_COMPARE(m_sync->answered.load(), 1);   // about the new library, while the first check hangs
        m_sync->release = true;
        QTRY_COMPARE(m_sync->answered.load(), 2);
        QTest::qWait(50);
        QCOMPARE(m_warning->text(), QString());
        QVERIFY(!m_warning->bannerVisible());
    }

    // Only the last check counts, even when an earlier one was about the same folder.
    void aLateAnswerToAnEarlierCheckIsDropped()
    {
        const QString folder = m_songs->folder();
        m_sync->sync(folder, SyncService::ICloud);
        m_sync->hangOn = folder;
        watch();
        QTRY_COMPARE(m_sync->hanging.load(), 1);

        const auto later = std::make_shared<FakeSync>();
        m_warning->setCheck(FakeSync::check(later));   // iCloud no longer syncs it
        QTRY_COMPARE(later->answered.load(), 1);
        m_sync->release = true;
        QTRY_COMPARE(m_sync->answered.load(), 1);
        QTest::qWait(50);
        QCOMPARE(m_warning->text(), QString());
    }

    void quittingDoesntWaitForTheCheck()
    {
        m_sync->hangOn = m_songs->folder();
        watch();
        QTRY_COMPARE(m_sync->hanging.load(), 1);
        m_warning.reset();
        QCOMPARE(m_sync->hanging.load(), 1);
    }

    void closingTheLibraryEndsTheWarning()
    {
        m_sync->sync(m_songs->folder(), SyncService::ICloud);
        watch();
        QTRY_VERIFY(m_warning->bannerVisible());
        m_songs->closeLibrary();
        QCOMPARE(m_warning->text(), QString());
        QCOMPARE(m_warning->textWithFolder(), QString());
        QVERIFY(!m_warning->bannerVisible());
    }

    // The operator window shows the banner. The banner doesn't take keyboard focus, and Dismiss hides it.
    void theBannerShowsAndIsDismissed()
    {
        m_sync->sync(m_songs->folder(), SyncService::ICloud);
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QQuickItem *banner = item(window, "syncedFolderBanner");
        QVERIFY(!banner->isVisible());
        const QQuickItem *focused = window->activeFocusItem();

        appWarning()->setCheck(FakeSync::check(m_sync));
        QTRY_VERIFY(banner->isVisible());
        QCOMPARE(window->activeFocusItem(), focused);
        QCOMPARE(banner->property("text").toString(), appWarning()->textWithFolder());
        QTest::qWait(100);   // the layout settles
        snapshot(window, "synced-folder-banner");

        QQuickItem *dismiss = item(window, "dismissSyncedFolder");
        QTest::mouseClick(window, Qt::LeftButton, {}, centre(dismiss));
        QTRY_VERIFY(!banner->isVisible());
        QCOMPARE(window->activeFocusItem(), focused);
    }

    // The setup continues when the operator chooses a synced folder, and its next step shows the warning. The
    // setup's dialog covers the banner.
    void theSetupWarnsAboutASyncedFolder()
    {
        QTemporaryDir home;
        const QString offered = QDir(home.path()).filePath("Visualis");
        m_sync->sync(offered, SyncService::ICloud);
        m_songs->closeLibrary();
        QQuickWindow *window = loadOperatorWindow();
        appWarning()->setCheck(FakeSync::check(m_sync));
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        location->openAtLaunch(offered, QDir(home.path()).filePath("Old/Visualis"));
        QTRY_VERIFY(window->findChild<QObject *>("firstRunDialog")->property("visible").toBool());
        QVERIFY(!item(window, "firstRunSyncedFolder")->isVisible());

        QVERIFY(QMetaObject::invokeMethod(item(window, "firstRunUseOffered"), "clicked"));
        QCOMPARE(location->step(), LibraryLocation::Step::ChooseDisplays);
        QTRY_VERIFY(item(window, "firstRunSyncedFolder")->isVisible());
        QCOMPARE(item(window, "firstRunSyncedFolder")->property("text").toString(), appWarning()->textWithFolder());
    }

    // Settings > General shows the warning under the library's folder, even after the operator dismisses the
    // banner.
    void generalSettingsKeepsTheLine()
    {
        m_sync->sync(m_songs->folder(), SyncService::ICloud);
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "General")));
        QTRY_VERIFY(findItem(settings->contentItem(), "syncedFolderWarning"));
        QQuickItem *line = findItem(settings->contentItem(), "syncedFolderWarning");
        QVERIFY(!line->isVisible());

        appWarning()->setCheck(FakeSync::check(m_sync));
        QTRY_VERIFY(appWarning()->bannerVisible());
        appWarning()->dismiss();
        QVERIFY(line->isVisible());
        QCOMPARE(line->property("text").toString(), appWarning()->text());
        QTest::qWait(100);   // the layout settles
        snapshot(settings, "synced-folder-settings");
    }

private:
    void watch()
    {
        m_warning = std::make_unique<SyncedFolderWarning>(m_songs);
        m_warning->setLiveCheck([this] { return m_isLive; });
        m_warning->setCheck(FakeSync::check(m_sync));
    }
    SyncedFolderWarning *appWarning() const
    {
        return m_engine->singletonInstance<SyncedFolderWarning *>("Visualis.Ui", "SyncedFolderWarning");
    }

    std::shared_ptr<FakeSync> m_sync;
    bool m_isLive = false;
    std::unique_ptr<SyncedFolderWarning> m_warning;
};

QTEST_MAIN(SyncedFolderTest)
#include "tst_syncedfolder.moc"

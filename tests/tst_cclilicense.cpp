#include "library/cclilicense.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "otherprogram.h"
#include "template/templatestore.h"
#include "unreadabletable.h"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

using namespace visualis;

// The church's CCLI license number (#362), which Settings edits and a lyrics template's
// credit line shows. The library's settings store it.
class CcliLicenseTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_folder = m_dir.filePath(QString::number(++m_n));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(m_folder));
        m_license = m_engine->singletonInstance<CcliLicense *>("Visualis.Ui", "CcliLicense");
        QCOMPARE(m_license, m_songs->ccliLicenseSetting());   // one instance, QML's and C++'s
    }

    void cleanup() { m_engine.reset(); }

    void aNumberIsSavedTrimmedAndSignalled()
    {
        QVERIFY(m_license->number().isEmpty());
        QSignalSpy changed(m_license, &CcliLicense::numberChanged);
        QVERIFY(m_license->setNumber("  7654321 "));
        QCOMPARE(m_license->number(), QStringLiteral("7654321"));
        QCOMPARE(m_songs->ccliLicense(), QStringLiteral("7654321"));
        QCOMPARE(changed.count(), 1);
        QVERIFY(m_license->report().isEmpty());

        QVERIFY(m_license->setNumber("7654321"));   // the same: nothing to save or signal
        QCOMPARE(changed.count(), 1);

        QVERIFY(m_license->setNumber(""));   // cleared
        QVERIFY(m_songs->ccliLicense().isEmpty());
        QCOMPARE(changed.count(), 2);
    }

    // The number belongs to the library. Each library keeps its own.
    void theNumberFollowsTheOpenLibrary()
    {
        QVERIFY(m_license->setNumber("7654321"));
        QSignalSpy changed(m_license, &CcliLicense::numberChanged);
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        QVERIFY(m_license->number().isEmpty());
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_license->number(), QStringLiteral("7654321"));
        QCOMPARE(changed.count(), 2);
    }

    void aNumberTooLongIsRefusedAndSaysSo()
    {
        QVERIFY(m_license->setNumber("7654321"));
        QVERIFY(!m_license->setNumber(QString(41, u'1')));
        QCOMPARE(m_license->number(), QStringLiteral("7654321"));
        QVERIFY2(m_license->report().contains("40"), qPrintable(m_license->report()));
        QVERIFY(m_license->setNumber(QString(40, u'1')));
        QVERIFY(m_license->report().isEmpty());
    }

    void aNumberTheLibraryCantTakeIsUndoneAndSaysSo()
    {
        OtherProgram other(m_folder);
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_license->setNumber("7654321"));
        QVERIFY(t.elapsed() < 1000);   // didn't wait on the lock
        QVERIFY(m_license->number().isEmpty());
        QVERIFY2(m_license->report().contains("in use"), qPrintable(m_license->report()));
        QVERIFY(other.releaseLock());
        QVERIFY(m_license->setNumber("7654321"));
        QVERIFY(m_license->report().isEmpty());
    }

    // A new number shows on screen at once, for example on a library song that is live in a
    // template with its credit on.
    void aNewNumberShowsOnTheLiveSong()
    {
        const std::optional<Song> song = creditedSong();
        QVERIFY(song);
        QVERIFY(m_songs->goLive(0));

        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QCOMPARE(live->content().regions.value("credit").text, QStringLiteral("Joy\nCCLI Song # 1234567"));
        QVERIFY(m_license->setNumber("7654321"));
        QCOMPARE(live->content().regions.value("credit").text,
                 QStringLiteral("Joy\nCCLI Song # 1234567 · CCLI License # 7654321"));
    }

    // #611. A retry that reads the number changes nothing on screen. The number shows once a song goes live
    // again.
    void aNumberReadLateLeavesTheLiveSongAsItIs()
    {
        const std::optional<Song> song = creditedSong();
        QVERIFY(song);
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(readLate([&] { return m_songs->goLive(0); }));
        QCOMPARE(live->content().regions.value("credit").text, kWithoutLicense);
        emit m_songs->templateLibrary()->templatesChanged();   // renders the live song again
        QCOMPARE(live->content().regions.value("credit").text, kWithoutLicense);
        QVERIFY(m_license->setNumber("1112223"));   // the operator's own change does show
        QVERIFY(live->content().regions.value("credit").text.contains("1112223"));
        QVERIFY(m_license->setNumber("7654321"));
        QVERIFY(m_songs->goLive(0));
        QCOMPARE(live->content().regions.value("credit").text, kWithLicense);
    }

    // #611. The same is true of a live song in a service. The service's other songs take the number, so the next
    // song to go live shows it. The first song also takes the number once it has left the screen.
    void aNumberReadLateReachesTheServicesOtherSongs_data()
    {
        QTest::addColumn<bool>("previous");
        QTest::newRow("back with a click") << false;
        QTest::newRow("back with Previous") << true;
    }

    void aNumberReadLateReachesTheServicesOtherSongs()
    {
        QFETCH(bool, previous);
        const auto back = [previous](LiveState *live, ServiceList *services) {
            return previous ? live->previous() : services->goLive(0);
        };
        const std::optional<Song> song = creditedSong();
        QVERIFY(song);
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(services->createService("Sunday"));
        const QString songId = song->id.toString(QUuid::WithoutBraces);
        QVERIFY(services->addSong(songId) && services->addSong(songId));
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(readLate([&] { return services->goLive(0); }));
        QCOMPARE(live->content().regions.value("credit").text, kWithoutLicense);
        emit m_songs->storedSongsChanged();   // as saving any song does
        QCOMPARE(live->content().regions.value("credit").text, kWithoutLicense);
        QCOMPARE(live->serviceItems().value(0).ccliLicense, QString());
        QCOMPARE(live->serviceItems().value(1).ccliLicense, QStringLiteral("7654321"));
        QVERIFY(services->goLive(0));   // a click on the live song only moves within it
        QCOMPARE(live->content().regions.value("credit").text, kWithoutLicense);
        QVERIFY(services->goLive(1));
        QCOMPARE(live->content().regions.value("credit").text, kWithLicense);
        QVERIFY(back(live, services));
        QCOMPARE(live->itemId(), services->liveItems().value(0).id());
        QCOMPARE(live->content().regions.value("credit").text, kWithLicense);
    }

    void theOperatorsChangeReachesASongKeptByALateRead()
    {
        QVERIFY(creditedSong());
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(services->createService("Sunday"));
        QVERIFY(services->addSong(m_songs->selectedId()));
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(readLate([&] { return services->goLive(0); }));
        QCOMPARE(live->content().regions.value("credit").text, kWithoutLicense);
        QVERIFY(m_license->setNumber("1112223"));
        QVERIFY(live->content().regions.value("credit").text.contains("1112223"));
    }

    // #611 review. A kept song that can't be loaded as it leaves the screen keeps the slides it had.
    void aKeptSongThatCantBeLoadedKeepsItsSlides()
    {
        QVERIFY(creditedSong());
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(services->createService("Sunday"));
        QVERIFY(services->addSong(m_songs->selectedId()) && services->addSong(m_songs->selectedId()));
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(readLate([&] { return services->goLive(0); }));
        UnreadableTable songs(m_songs->library()->database(), "song");
        QVERIFY(songs.hide());
        QVERIFY(services->goLive(1));
        QVERIFY(songs.restore());
        QVERIFY(live->previous());
        QCOMPARE(live->itemId(), services->liveItems().value(0).id());
        QCOMPARE(live->content().regions.value("main").text, QStringLiteral("Joy to the world"));
    }

    // #611 review. A read that fails isn't the operator taking the number away, so the live song's credit
    // doesn't change, then or when the retry reads the number.
    void aFailedReadLeavesTheLiveSongsNumber()
    {
        QVERIFY(creditedSong());
        QVERIFY(m_license->setNumber("7654321"));
        QVERIFY(m_songs->goLive(0));
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QStringList credits;
        connect(live, &LiveState::changed, this, [&] { credits << live->content().regions.value("credit").text; });
        QVERIFY(readLate([] { return true; }));
        credits << live->content().regions.value("credit").text;
        credits.removeDuplicates();
        QCOMPARE(credits, QStringList{kWithLicense});
        disconnect(live, nullptr, this, nullptr);
    }

    void aLibrarySwitchEndsWithThatLibrarysNumber()
    {
        QVERIFY(m_license->setNumber("7654321"));
        const QString other = m_dir.filePath("without-a-number");
        QVERIFY(m_songs->openLibrary(other));
        QCOMPARE(m_songs->ccliLicense(), QString());
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_songs->ccliLicense(), QStringLiteral("7654321"));
        m_songs->closeLibrary();
        QCOMPARE(m_songs->ccliLicense(), QString());
        QVERIFY(m_songs->openLibrary(other));
        QCOMPARE(m_songs->ccliLicense(), QString());
        QVERIFY(creditedSong());
        QVERIFY(m_songs->goLive(0));
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QCOMPARE(live->content().regions.value("credit").text, kWithoutLicense);
    }

    // #611 review. Leaving a kept song reads its stored copy as the next slide goes live, so it can't wait on
    // another program's lock.
    void leavingAKeptSongDoesntWaitOnALock()
    {
        QVERIFY(creditedSong());
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(services->createService("Sunday"));
        QVERIFY(services->addSong(m_songs->selectedId()) && services->addSong(m_songs->selectedId()));
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(readLate([&] { return services->goLive(0); }));
        {
            OtherProgram other(m_folder);
            QVERIFY(other.holdExclusiveLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(live->next());
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        }
        QVERIFY(services->liveItems().value(0).warnings.join(' ').contains("couldn't be loaded"));
        QVERIFY(live->previous());
        QCOMPARE(live->itemId(), services->liveItems().value(0).id());
        QCOMPARE(live->content().regions.value("main").text, QStringLiteral("Joy to the world"));
        // The library waits on locks again, and reads.
        QVERIFY(m_songs->loadSong(QUuid::fromString(m_songs->selectedId())));
        QSqlQuery timeout(m_songs->library()->database());
        QVERIFY(timeout.exec("PRAGMA busy_timeout") && timeout.next());
        QCOMPARE(timeout.value(0).toInt(), Library::kBusyTimeoutMs);
    }

private:
    const QString kWithoutLicense = QStringLiteral("Joy\nCCLI Song # 1234567");
    const QString kWithLicense = QStringLiteral("Joy\nCCLI Song # 1234567 · CCLI License # 7654321");

    // This is a selected library song in a template whose credit is on.
    std::optional<Song> creditedSong()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Credited";
        t.creditSlides = CreditSlides::First;
        t.regions << creditRegion(t);
        if (!m_songs->templateLibrary()->save(t, TemplateStore::Lock::Wait).ok)
            return std::nullopt;
        if (!m_songs->createFromPaste("Joy", "Verse 1\nJoy to the world\n"))
            return std::nullopt;
        std::optional<Song> song = m_songs->loadSong(QUuid::fromString(m_songs->selectedId()));
        if (!song)
            return std::nullopt;
        song->defaultTemplate = t.id;
        song->credits.ccliNumber = "1234567";
        return m_songs->saveSong(*song).ok ? song : std::nullopt;
    }

    // Stores a number that the app can't read yet, because another program has the library locked. Runs
    // `meanwhile` before the retry reads the number.
    bool readLate(const std::function<bool()> &meanwhile)
    {
        {
            if (!m_songs->library()->setSetting("ccli_license", "7654321").ok()
                || !useRollbackJournal(*m_songs->library()))
                return false;
            OtherProgram other(m_folder);
            if (!other.holdExclusiveLock())
                return false;
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("license number couldn't be read.*in use"));
            m_license->reload();
        }
        return m_license->number().isEmpty() && meanwhile()
            && QTest::qWaitFor([&] { return m_license->number() == "7654321"; }) && m_license->readProblem().isEmpty();
    }

    QTemporaryDir m_dir;
    QString m_folder;
    int m_n = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    CcliLicense *m_license = nullptr;
};

QTEST_MAIN(CcliLicenseTest)
#include "tst_cclilicense.moc"

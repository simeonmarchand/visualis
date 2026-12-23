#include "fakevideo.h"
#include "background/backgroundplayer.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "output/airquestions.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"
#include "output/testpattern.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

namespace {

QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

// A song with a two-slide verse and a one-slide chorus, played verse, chorus, verse.
Song joy()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy to the World";   // public domain
    s.groups = {Group{QUuid::createUuid(), "Verse", "#0078cc", {"Joy to the world", "Let earth receive her King"}},
                Group{QUuid::createUuid(), "Chorus", "#cc0078", {"And heaven and nature sing"}}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id, s.groups[1].id, s.groups[0].id}, {}},
                      Arrangement{QUuid::createUuid(), "Short", {s.groups[0].id}, {}}};
    return s;
}

LiveItem taken(const Song &song) { return liveSong(song, {}, templateSet({}), {}); }

// The outputs as they are at launch, as in tst_testpattern: the operator is on Fake A, the audience on
// Fake B and the stage on Fake C. The livestream has no display.
struct Room
{
    QQuickWindow operatorWindow;
    QQuickWindow audience;
    QQuickWindow stage;
    QQuickWindow livestream;
    OutputController outputs;
    LiveState live;
    LivestreamLook look;
    BackgroundPlayer player{&live, [](MediaAsset::Kind) { return std::make_unique<FakeVideo>(); }};
    SongLibrary songs;
    TemplateLibrary templates{&songs};
    StageLayout layout{&templates};
    TestPattern pattern{&outputs, &live, &layout, &look, &player};
    bool sessionEnding = false;
    AirQuestions questions{&outputs, &live, &pattern, &layout, &look, [this] { return sessionEnding; }};

    Room()
    {
        operatorWindow.setScreen(QGuiApplication::screens().constFirst());
        outputs.setOperatorWindow(&operatorWindow);
        outputs.addOutput("audience", &audience);
        outputs.addOutput("stage", &stage);
        outputs.addOutput("livestream", &livestream);
    }

    // Moves the stage's display to the livestream.
    void putTheLivestreamOnADisplay()
    {
        outputs.assign("livestream", outputs.displays().constLast().toMap().value("ref").toString());
    }
    bool asks() const { return !questions.quitTitle().isEmpty(); }
};

} // namespace

// Tests when the app asks before something live goes away, and what it asks (#580).
class AirQuestionsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QCOMPARE(QGuiApplication::screens().size(), 3); }
    void init() { QSettings().clear(); }

    void quittingAsksOnlyWhileAnOutputShowsSomething()
    {
        Room room;
        QVERIFY(!room.asks());

        QVERIFY(room.live.show(taken(joy())));
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while \"Joy to the World\" is on screen?"));
        QCOMPARE(room.questions.quitMessage(),
                 QStringLiteral("The Audience and Stage outputs close, and their displays go back to the desktop."));

        // The stage still draws the cleared slide, dimmed, but nothing is live.
        room.live.clearAll();
        QVERIFY(!room.asks());
        QCOMPARE(room.questions.quitMessage(), QString());
    }

    // With no display for an output, nobody sees what it draws. Turned off, it draws black.
    void onlyAnOutputPeopleCanSeeCounts()
    {
        Room room;
        QVERIFY(room.live.show(taken(joy())));
        room.outputs.setTurnedOff("audience", true);
        QCOMPARE(room.questions.quitMessage(),
                 QStringLiteral("The Stage output closes, and its display goes back to the desktop."));
        room.outputs.setTurnedOff("stage", true);
        QVERIFY(!room.asks());

        room.putTheLivestreamOnADisplay();
        QCOMPARE(room.questions.quitMessage(),
                 QStringLiteral("The Livestream output closes, and its display goes back to the desktop."));
        room.look.setShowsLyrics(false);
        QVERIFY(!room.asks());
    }

    void theQuestionNamesWhatsOn()
    {
        Room room;
        room.live.setMediaCheck([](const QUuid &) { return MediaCheck{.status = MediaStatus::Ok, .path = "/synthetic/logo.png"}; });
        QVERIFY(room.live.pickBackground("#112233"));
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while a background is on screen?"));

        // The slide's text is cleared, so only the background is left of it.
        QVERIFY(room.live.show(taken(joy())));
        room.live.clearText();
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while a background is on screen?"));

        room.live.setLogo(QUuid::createUuid());
        QVERIFY(room.live.goToLogo());
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while the logo is on screen?"));
        room.live.clearAll();

        const StageMessage wrapUp{.id = QUuid::createUuid(), .text = "Wrap up"};
        room.live.stageMessage()->setSaved({wrapUp});
        QVERIFY(room.live.stageMessage()->show(wrapUp.id));
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while a stage message is on screen?"));
        room.live.stageMessage()->clear();
        QVERIFY(!room.asks());
    }

    // Under black the audience sees nothing, but the stage still shows the slide.
    void blackHidesTheAudienceButNotTheStage()
    {
        Room room;
        QVERIFY(room.live.show(taken(joy())));
        room.live.goToBlack();
        QCOMPARE(room.questions.audienceOffTitle(), QString());
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while \"Joy to the World\" is on screen?"));
        QVERIFY(room.questions.quitMessage().startsWith("The Stage output closes"));
    }

    void turningTheAudienceOffAsksOnlyWhileItShowsSomething()
    {
        Room room;
        QCOMPARE(room.questions.audienceOffTitle(), QString());
        QVERIFY(room.live.show(taken(joy())));
        QCOMPARE(room.questions.audienceOffTitle(), QStringLiteral("Turn off the audience output?"));
        QCOMPARE(room.questions.audienceOffMessage(),
                 QStringLiteral("\"Joy to the World\" is on screen. The audience sees black until you turn the output back on."));
        room.live.clearAll();
        QVERIFY(room.live.pickBackground("#112233"));
        QVERIFY(room.questions.audienceOffMessage().startsWith("A background is on screen."));

        room.pattern.choose(TestPattern::White, "audience");   // the audience sees the pattern, not the song
        QCOMPARE(room.questions.audienceOffTitle(), QString());
        room.pattern.stop();
        room.outputs.setTurnedOff("audience", true);   // turning it back on never asks
        QCOMPARE(room.questions.audienceOffTitle(), QString());
        QCOMPARE(room.questions.audienceOffMessage(), QString());
    }

    // The service goes on while a question is open.
    void theQuestionFollowsWhatsLive()
    {
        Room room;
        QVERIFY(room.live.show(taken(joy())));
        QSignalSpy changed(&room.questions, &AirQuestions::changed);
        Song grace = joy();
        grace.title = "Amazing Grace";
        QVERIFY(room.live.show(taken(grace)));
        QVERIFY(changed.count() > 0);
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while \"Amazing Grace\" is on screen?"));
    }

    // Qt answers a Quit event by closing every window, the newest first, so the outputs would close first.
    void aQuitEventClosesNothingUntilTheOperatorAnswers()
    {
        Room room;
        QVERIFY(room.live.show(taken(joy())));
        QTRY_VERIFY(room.audience.isVisible());
        QSignalSpy asked(&room.questions, &AirQuestions::quitAsked);
        const auto sendQuit = [] {
            QEvent quit(QEvent::Quit);
            QCoreApplication::sendEvent(qApp, &quit);
            return quit.isAccepted();
        };
        QVERIFY(!sendQuit());
        QCOMPARE(asked.count(), 1);
        QVERIFY(room.audience.isVisible());
        QVERIFY(!room.questions.mayQuit());
        QCOMPARE(asked.count(), 2);

        room.questions.quitAnyway();
        QVERIFY(room.questions.mayQuit());
        QCOMPARE(asked.count(), 2);
    }

    // A slide can go live between the answer and the end of the app. Quitting doesn't ask again.
    void quittingWithNothingLiveNeverAsks()
    {
        Room room;
        QSignalSpy asked(&room.questions, &AirQuestions::quitAsked);
        QVERIFY(room.questions.mayQuit());
        QVERIFY(room.live.show(taken(joy())));
        QVERIFY(room.questions.mayQuit());
        QCOMPARE(asked.count(), 0);
    }

    // macOS waits for the app to quit before it logs out, restarts or shuts down.
    void aLogoutNeverAsks()
    {
        Room room;
        QVERIFY(room.live.show(taken(joy())));
        QSignalSpy asked(&room.questions, &AirQuestions::quitAsked);
        room.sessionEnding = true;
        QVERIFY(room.questions.mayQuit());
        room.sessionEnding = false;   // Qt sends the app's own Quit event later, on its own
        QVERIFY(room.questions.mayQuit());
        QCOMPARE(asked.count(), 0);
    }

    void anEditAsksOnlyIfItChangesWhatsOnAir()
    {
        Room room;
        const Song song = joy();
        const QString id = idText(song.id), verse = idText(song.groups[0].id), chorus = idText(song.groups[1].id);
        const QString arrangement = idText(song.arrangements[0].id), other = idText(song.arrangements[1].id);
        const AirQuestions &q = room.questions;
        QVERIFY(!q.disablingChangesAir(id, {verse + "/1"}));
        QVERIFY(!q.removingGroupChangesAir(id, verse));

        QVERIFY(room.live.show(taken(song), 1));   // the verse's second slide
        QVERIFY(q.disablingChangesAir(id, {chorus + "/0", verse + "/1"}));
        QVERIFY(!q.disablingChangesAir(id, {verse + "/0", chorus + "/0"}));
        QVERIFY(!q.disablingChangesAir(idText(QUuid::createUuid()), {verse + "/1"}));
        QVERIFY(q.deletingChangesAir(id, verse + "/0"));   // it renumbers the live slide
        QVERIFY(!q.deletingChangesAir(id, chorus + "/0"));
        QVERIFY(q.removingGroupChangesAir(id, verse));
        QVERIFY(!q.removingGroupChangesAir(id, chorus));
        QVERIFY(!q.removingGroupChangesAir(idText(QUuid::createUuid()), verse));

        // The verse plays twice, so it's still in the order after one of its steps goes.
        QVERIFY(!q.removingStepChangesAir(id, arrangement, verse));
        QVERIFY(room.live.show(taken(song), 2));   // the chorus, which plays once
        QVERIFY(q.removingStepChangesAir(id, arrangement, chorus));
        QVERIFY(!q.removingStepChangesAir(id, arrangement, verse));
        QVERIFY(!q.removingStepChangesAir(id, other, chorus));   // not the arrangement that's live

        room.live.clearAll();
        QVERIFY(!q.disablingChangesAir(id, {chorus + "/0"}));
        QVERIFY(!q.deletingChangesAir(id, chorus + "/0"));
        QVERIFY(!q.removingGroupChangesAir(id, chorus));
        QVERIFY(!q.removingStepChangesAir(id, arrangement, chorus));
    }

    // A song with no arrangement plays its groups in order, and the editor makes one for its first change.
    void aSongWithoutArrangementsAsksToo()
    {
        Room room;
        Song song = joy();
        song.arrangements.clear();
        QVERIFY(room.live.show(taken(song), 2));
        QVERIFY(room.questions.removingStepChangesAir(idText(song.id), "", idText(song.groups[1].id)));
        QVERIFY(!room.questions.removingStepChangesAir(idText(song.id), "", idText(song.groups[0].id)));
    }
};

QTEST_MAIN(AirQuestionsTest)
#include "tst_airquestions.moc"

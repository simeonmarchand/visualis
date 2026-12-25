#include "fakevideo.h"
#include "background/backgroundplayer.h"
#include "library/librarybackup.h"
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
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

Song joy()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy to the World";   // public domain
    s.groups = {Group{QUuid::createUuid(), "Verse", "#0078cc", {"Joy to the world", "Let earth receive her King"}}};
    return s;
}

LiveItem taken(const Song &song) { return liveSong(song, {}, templateSet({}), {}); }

// The outputs as they are at launch, as in tst_testpattern. The operator is on Fake A, the audience on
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
    AirQuestions questions{{&outputs, &live, &layout, &look, &player}, &pattern, [this] { return sessionEnding; }};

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
    // This needs an open library.
    void mirrorTheAudienceOnTheStage()
    {
        Template t = builtInStageTemplate();
        t.id = QUuid();
        t.name = "Mirror";
        t.regions.resize(1);
        t.regions[0].source = RegionSource::AudienceOutput;
        if (!templates.save(t).ok)
            qFatal("stage template didn't save");
        layout.choose(t.id.toString(QUuid::WithoutBraces));
        if (layout.sources() != QList<RegionSource>{RegionSource::AudienceOutput})
            qFatal("the stage doesn't draw the mirror");
    }
    void putUpAProp()
    {
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        live.props()->setSaved({giving});
        live.props()->toggle(giving.id);
    }
    bool asks() const { return !questions.quitTitle().isEmpty(); }
};

} // namespace

// Tests when the app asks before something live is removed, and what it asks (#580).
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

    // If an output has no display, nobody sees what it draws. If it is turned off, it draws black.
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

        // The slide's text is cleared, so only its background is left.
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

    // Only a prop (#376) is up. The stage and the livestream don't show it.
    void aPropAloneIsAskedAbout()
    {
        Room room;
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        room.live.props()->setSaved({giving});
        room.putTheLivestreamOnADisplay();
        QVERIFY(!room.asks());
        room.live.props()->toggle(giving.id);
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while the prop \"Giving\" is on screen?"));
        QCOMPARE(room.questions.quitMessage(),
                 QStringLiteral("The Audience output closes, and its display goes back to the desktop."));
        QVERIFY2(room.questions.audienceOffMessage().startsWith("The prop \"Giving\" is on screen."),
                 qPrintable(room.questions.audienceOffMessage()));

        QVERIFY(room.live.show(taken(joy())));   // the stage dims a cleared slide, which isn't live
        room.live.clearText();
        QCOMPARE(room.questions.quitMessage(),
                 QStringLiteral("The Audience output closes, and its display goes back to the desktop."));

        const Prop second{.id = QUuid::createUuid(), .name = "Welcome", .text = "Hello"};
        room.live.props()->setSaved({giving, second});
        room.live.props()->toggle(second.id);
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while a prop is on screen?"));
        room.live.clearAll();
        QVERIFY(!room.asks());
    }

    // Under black nobody sees the prop (#376), so the question names what the stage shows.
    void theQuestionNamesOnlyAPropThatShows()
    {
        Room room;
        room.putUpAProp();
        room.live.goToBlack();
        QVERIFY(!room.asks());
        const StageMessage wrapUp{.id = QUuid::createUuid(), .text = "Wrap up"};
        room.live.stageMessage()->setSaved({wrapUp});
        QVERIFY(room.live.stageMessage()->show(wrapUp.id));
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while a stage message is on screen?"));
        room.live.goToBlack();   // uncovers it
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while the prop \"Giving\" is on screen?"));
        room.outputs.setTurnedOff("audience", true);
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while a stage message is on screen?"));
    }

    // A stage layout with a mirror of the audience shows the props for as long as the audience output does.
    void theStagesMirrorCountsForAProp()
    {
        QTemporaryDir dir;
        Room room;
        QVERIFY(room.songs.openLibrary(dir.filePath("library")));
        room.mirrorTheAudienceOnTheStage();
        QVERIFY(!room.asks());
        room.putUpAProp();
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while the prop \"Giving\" is on screen?"));
        QCOMPARE(room.questions.quitMessage(),
                 QStringLiteral("The Audience and Stage outputs close, and their displays go back to the desktop."));

        room.live.goToBlack();
        QVERIFY(!room.asks());
        room.live.goToBlack();
        QVERIFY(room.asks());
        room.outputs.setTurnedOff("audience", true);   // the mirror is black too
        QVERIFY(!room.asks());
    }

    void theLivestreamNeverCountsForAProp()
    {
        Room room;
        room.putTheLivestreamOnADisplay();
        room.outputs.setTurnedOff("audience", true);
        room.outputs.setTurnedOff("stage", true);
        room.putUpAProp();
        QVERIFY(!room.asks());
        LiveItem untitled = taken(joy());
        untitled.song.title.clear();
        QVERIFY(room.live.show(untitled));
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while text is on screen?"));
    }

    // The song's lower third goes only to the livestream, so the audience question names what the audience sees.
    void theAudienceQuestionNamesWhatTheAudienceSees()
    {
        Room room;
        LiveItem item = taken(joy());
        for (LiveSlide &s : item.slides) {
            s.lowerThird = std::exchange(s.content, std::nullopt);
            s.lowerThird->route = LowerThirdRoute::Livestream;
        }
        QVERIFY(room.live.pickBackground("#112233"));
        QVERIFY(room.live.show(item));
        QVERIFY2(room.questions.audienceOffMessage().startsWith("A background is on screen."),
                 qPrintable(room.questions.audienceOffMessage()));
    }

    // The same with a prop (#376) in place of the background, for both questions.
    void aLivestreamOnlyLowerThirdIsntWhatTheAudienceSees()
    {
        Room room;
        LiveItem item = taken(joy());
        for (LiveSlide &s : item.slides) {
            s.lowerThird = std::exchange(s.content, std::nullopt);
            s.lowerThird->route = LowerThirdRoute::Livestream;
        }
        QVERIFY(room.live.show(item));
        room.outputs.setTurnedOff("stage", true);
        QVERIFY(!room.asks());
        room.putUpAProp();
        QVERIFY2(room.questions.audienceOffMessage().startsWith("The prop \"Giving\" is on screen."),
                 qPrintable(room.questions.audienceOffMessage()));
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while the prop \"Giving\" is on screen?"));
    }

    // A blank slide with no background counts as live, but the audience sees only the prop.
    void aBlankSlideIsntWhatTheAudienceSees()
    {
        Song blank = joy();
        blank.groups[0].slides = {QString()};
        Room room;
        QVERIFY(room.live.show(taken(blank)));
        room.outputs.setTurnedOff("stage", true);
        QVERIFY(!room.asks());
        room.putUpAProp();
        QVERIFY2(room.questions.audienceOffMessage().startsWith("The prop \"Giving\" is on screen."),
                 qPrintable(room.questions.audienceOffMessage()));
        QCOMPARE(room.questions.quitTitle(), QStringLiteral("Quit while the prop \"Giving\" is on screen?"));
    }

    // Backups, restores and library changes wait while the audience sees a prop.
    void aPropAloneMakesTheServiceLive()
    {
        Room room;
        QVERIFY(!serviceIsLive(room.live, room.outputs));
        room.putUpAProp();
        QVERIFY(serviceIsLive(room.live, room.outputs));
        room.live.props()->clear();
        const Prop gone{.id = QUuid::createUuid(), .name = "Gone", .kind = PropKind::Picture, .media = QUuid::createUuid()};
        room.live.props()->setSaved({gone});
        room.live.props()->toggle(gone.id);
        QVERIFY(!serviceIsLive(room.live, room.outputs));   // its picture isn't there, so it draws nothing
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

    // What's live can change while a question is open.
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

    // Qt handles a Quit event by closing every window, the newest first, so the outputs would close first.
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
        QVERIFY(!room.questions.requestQuit());
        QCOMPARE(asked.count(), 2);

        room.questions.quitAnyway();
        QVERIFY(room.questions.requestQuit());
        QCOMPARE(asked.count(), 2);
    }

    // A slide can go live after the app starts to quit and before it exits. Quitting doesn't ask then.
    void quittingWithNothingLiveNeverAsks()
    {
        Room room;
        QSignalSpy asked(&room.questions, &AirQuestions::quitAsked);
        QVERIFY(room.questions.requestQuit());
        QVERIFY(room.live.show(taken(joy())));
        QVERIFY(room.questions.requestQuit());
        QCOMPARE(asked.count(), 0);
    }

    // macOS waits for the app to quit before it logs out, restarts or shuts down.
    void aLogoutNeverAsks()
    {
        Room room;
        QVERIFY(room.live.show(taken(joy())));
        QSignalSpy asked(&room.questions, &AirQuestions::quitAsked);
        room.sessionEnding = true;
        QVERIFY(room.questions.requestQuit());
        room.sessionEnding = false;   // Qt sends the app's own Quit event later, on its own
        QVERIFY(room.questions.requestQuit());
        QCOMPARE(asked.count(), 0);
    }
};

QTEST_MAIN(AirQuestionsTest)
#include "tst_airquestions.moc"

#include "menuhelpers.h"
#include "operatorharness.h"
#include "background/backgroundplayer.h"
#include "library/librarylocation.h"
#include "live/songusagerecorder.h"
#include "live/songusagestore.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"
#include "output/stagestatus.h"
#include "output/testpattern.h"

#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

namespace {

QScreen *screenNamed(const QString &name)
{
    for (QScreen *s : QGuiApplication::screens()) {
        if (s->name() == name)
            return s;
    }
    qFatal("no screen %s", qPrintable(name));
}

// Saves `role`'s display choice, as the Displays page would have done in an earlier session.
void saveChoice(const QString &role, const QString &screen)
{
    QSettings settings;
    settings.setValue("outputs/" + role, screen);   // offscreen displays are known by name
    settings.setValue("outputs/" + role + "-position", screenNamed(screen)->geometry().topLeft());
}

// Builds an OutputController with the operator window on display A, or `operatorDisplay`, and every
// output window, without QML.
struct Outputs
{
    QQuickWindow operatorWindow;
    QQuickWindow audience;
    QQuickWindow stage;
    QQuickWindow livestream;
    OutputController controller;

    explicit Outputs(const QString &operatorDisplay = QStringLiteral("Fake A"))
    {
        operatorWindow.setScreen(screenNamed(operatorDisplay));
        controller.setOperatorWindow(&operatorWindow);
        controller.addOutput("audience", &audience);
        controller.addOutput("stage", &stage);
        controller.addOutput("livestream", &livestream);
    }

    // Returns the ref the Displays page offers for the display named `name`.
    QString ref(const QString &name)
    {
        for (const QVariant &d : controller.displays()) {
            if (d.toMap().value("label").toString().startsWith(name + " ("))
                return d.toMap().value("ref").toString();
        }
        return {};
    }
};

} // namespace

// Runs on the offscreen platform with three displays side by side, defined in
// fixtures/displays/three-displays.json. The displays are A, where the operator window opens,
// then B and C. Each output can go on a display of its own.
class OutputDisplaysTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { QCOMPARE(QGuiApplication::screens().size(), 3); }

    void init()
    {
        QSettings().remove("outputs");
        QVERIFY(initHarness());
    }

    void cleanup() { m_engine.reset(); }

    // With nothing saved, each output takes the next free display.
    void anOutputOnItsChosenDisplayIsPlacedThere()
    {
        Outputs outputs;
        const QString b = outputs.ref("Fake B");
        QVERIFY(!b.isEmpty());
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), b);
        QVERIFY(outputs.controller.onDisplay().contains("audience"));
        QVERIFY(outputs.audience.isVisible());
        QCOMPARE(outputs.audience.screen()->name(), QStringLiteral("Fake B"));
    }

    // The rail says a stage message (#373) or timer (#372) is on stage only when the stage output shows it.
    void aStageMessageOrTimerReachesTheStageOnlyWhenItsOutputShows()
    {
        saveChoice("stage", "Fake B");
        Outputs outputs;
        StageLayout layout(nullptr);   // draws Default, which has a Message and a Timer box
        visualis::StageMessageState message;
        LivestreamLook look;
        TestPattern pattern(&outputs.controller, m_live, &layout, &look, player());
        StageStatus status(&layout, &outputs.controller, &message, &pattern);
        QSignalSpy changed(&status, &StageStatus::changed);
        QTRY_VERIFY(outputs.controller.onDisplay().contains("stage"));
        QCOMPARE(status.messageProblem(), QString());
        QCOMPARE(status.timerProblem(), QString());

        changed.clear();
        outputs.controller.setTurnedOff("stage", true);
        QVERIFY(changed.size() > 0);
        QVERIFY2(status.messageProblem().contains("off"), qPrintable(status.messageProblem()));
        QCOMPARE(status.timerProblem(), status.messageProblem());
        outputs.controller.setTurnedOff("stage", false);
        QCOMPARE(status.messageProblem(), QString());

        // A test pattern (#426) on the stage covers both. One on the audience doesn't.
        changed.clear();
        pattern.choose(TestPattern::White, "audience");
        QCOMPARE(status.messageProblem(), QString());
        pattern.choose(TestPattern::White, "stage");
        QVERIFY(changed.size() > 0);
        QCOMPARE(status.messageProblem(), QStringLiteral("a test pattern is up"));
        QCOMPARE(status.timerProblem(), status.messageProblem());
        pattern.stop();
        QCOMPARE(status.messageProblem(), QString());

        changed.clear();
        // Reports the display as gone without removing it, because the offscreen platform can't unplug a display.
        emit qGuiApp->screenRemoved(screenNamed("Fake B"));
        QVERIFY(changed.size() > 0);
        QVERIFY2(status.messageProblem().contains("no stage display"), qPrintable(status.messageProblem()));
        QCOMPARE(status.timerProblem(), status.messageProblem());
    }

    // The audience's chosen display is the operator's, so the audience output is on a stand-in
    // display. It counts as on a display, but the Displays page's picker shows no display as
    // chosen. See #456.
    void anOutputOnAStandInDisplayIsPlacedButNotAssigned()
    {
        saveChoice("audience", "Fake A");
        Outputs outputs;
        QVERIFY(outputs.controller.onDisplay().contains("audience"));
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QVERIFY(outputs.audience.isVisible());
        QCOMPARE(outputs.audience.screen()->name(), QStringLiteral("Fake B"));
    }

    // The audience's display was unplugged before launch, so the audience output waits for it.
    void anOutputWaitingForItsDisplayIsNotPlaced()
    {
        QSettings settings;
        settings.setValue("outputs/audience", "Unplugged");
        settings.setValue("outputs/audience-position", QPoint(3000, 0));
        Outputs outputs;
        QVERIFY(!outputs.controller.onDisplay().contains("audience"));
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QVERIFY(!outputs.audience.isVisible());
    }

    // A song counts as used only while the audience output is on its display and turned on (#378).
    void songUsageFollowsTheAudienceOutput()
    {
        makeSongs({"Joy"});
        m_songs->goLive(0);
        Outputs outputs;
        QTRY_VERIFY(outputs.controller.onDisplay().contains("audience"));
        StageLayout layout(nullptr);
        LivestreamLook look;
        TestPattern pattern(&outputs.controller, m_live, &layout, &look, player());
        QDateTime now(QDate(2026, 12, 20), QTime(9, 0));
        SongUsageRecorder recorder(m_songs, m_live);
        recorder.setClock([&now] { return now; });
        recorder.setAwakeClock([&now] { return now.toMSecsSinceEpoch(); });
        recorder.setDelays(0, 0);
        const auto wait = [&](int seconds) {
            now = now.addSecs(seconds);
            recorder.update();
            QCoreApplication::processEvents();   // runs the save
        };
        const auto recorded = [&] { return visualis::songUsage(*m_songs->library(), now.date(), now.date()).entries.size(); };

        outputs.controller.setTurnedOff("audience", true);
        recorder.followOutputs(&outputs.controller, &pattern);
        wait(20);
        QCOMPARE(recorded(), 0);
        outputs.controller.setTurnedOff("audience", false);
        wait(6);
        emit qGuiApp->screenRemoved(screenNamed("Fake B"));   // unplugged
        wait(20);
        QCOMPARE(recorded(), 0);

        Outputs back;
        TestPattern backPattern(&back.controller, m_live, &layout, &look, player());
        recorder.followOutputs(&back.controller, &backPattern);
        wait(4);
        QCOMPARE(recorded(), 1);
    }

    // While a test pattern (#426) covers the song, the audience can't see it, so the time doesn't count.
    void aSongUnderATestPatternIsNotUsed()
    {
        makeSongs({"Joy"});
        m_songs->goLive(0);
        Outputs outputs;
        QTRY_VERIFY(outputs.controller.onDisplay().contains("audience"));
        StageLayout layout(nullptr);
        LivestreamLook look;
        TestPattern pattern(&outputs.controller, m_live, &layout, &look, player());
        QDateTime now(QDate(2026, 12, 20), QTime(9, 0));
        SongUsageRecorder recorder(m_songs, m_live);
        recorder.setClock([&now] { return now; });
        recorder.setAwakeClock([&now] { return now.toMSecsSinceEpoch(); });
        recorder.setDelays(0, 0);
        const auto wait = [&](int seconds) {
            now = now.addSecs(seconds);
            recorder.update();
            QCoreApplication::processEvents();   // runs the save
        };
        const auto recorded = [&] { return visualis::songUsage(*m_songs->library(), now.date(), now.date()).entries.size(); };

        recorder.followOutputs(&outputs.controller, &pattern);
        pattern.choose(TestPattern::White, "audience");
        wait(20);
        QCOMPARE(recorded(), 0);
        pattern.choose(TestPattern::White, "stage");
        wait(11);
        QCOMPARE(recorded(), 1);
    }

    // An unplugged display's output hides at once, without waiting for the displays to settle.
    // It also stops counting as on a display at once, not 2 s later. The Displays page's picker
    // stops showing the unplugged display as chosen at the same moment.
    void anUnpluggedDisplaysOutputIsNotPlacedAtOnce()
    {
        Outputs outputs;
        QVERIFY(outputs.audience.isVisible());
        QSignalSpy changed(&outputs.controller, &OutputController::placementChanged);
        // Reports the display as gone without removing it, because the offscreen platform can't unplug a display.
        emit qGuiApp->screenRemoved(screenNamed("Fake B"));
        QCOMPARE(changed.count(), 1);
        QVERIFY(!outputs.audience.isVisible());
        QCOMPARE(outputs.controller.onDisplay(), QStringList{"stage"});   // on C still
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QCOMPARE(outputs.controller.status().value("audience").toString(),
                 QStringLiteral("Waiting: display not connected"));
    }

    // The stage's picture boxes take the shape of the audience's display (#392). That is the display
    // the audience output is on, or the last one it was on while its display is unplugged. The shape
    // is 16:9 until the audience output has been on a display.
    void theAudienceAspectIsTheShapeOfItsDisplay()
    {
        {
            QSettings settings;
            settings.setValue("outputs/audience", "Unplugged");
            settings.setValue("outputs/audience-position", QPoint(3000, 0));
            Outputs waiting;
            QCOMPARE(waiting.controller.audienceAspect(), 16.0 / 9.0);
        }
        QSettings().remove("outputs");
        Outputs outputs;
        QCOMPARE(outputs.controller.audienceAspect(), 1000.0 / 700.0);   // Fake B
        emit qGuiApp->screenRemoved(screenNamed("Fake B"));
        QVERIFY(!outputs.audience.isVisible());
        QCOMPARE(outputs.controller.audienceAspect(), 1000.0 / 700.0);
    }

    // #509 review: the shape is kept from one launch to the next. After a crash, a reading comes
    // back split for the last display's shape even when that display isn't connected yet.
    void theAudienceAspectIsKeptForTheNextLaunch()
    {
        {
            Outputs outputs;
            QCOMPARE(outputs.controller.audienceAspect(), 1000.0 / 700.0);   // Fake B
        }
        QSettings settings;
        settings.setValue("outputs/audience", "Unplugged");
        settings.setValue("outputs/audience-position", QPoint(3000, 0));
        Outputs waiting;
        QVERIFY(!waiting.audience.isVisible());
        QCOMPARE(waiting.controller.audienceAspect(), 1000.0 / 700.0);
    }

    // An output in a window (#424) has the shape of the output's display. After that display is unplugged,
    // it keeps the same shape. It's 16:9 until the output has been on a display.
    void eachOutputsAspectIsTheShapeOfItsDisplay()
    {
        Outputs outputs;
        const auto aspect = [&outputs](const char *role) { return outputs.controller.aspects().value(role).toDouble(); };
        QCOMPARE(outputs.controller.aspects().size(), 3);
        QCOMPARE(aspect("audience"), 1000.0 / 700.0);   // Fake B
        QCOMPARE(aspect("stage"), 1000.0 / 700.0);      // Fake C
        QCOMPARE(aspect("livestream"), 16.0 / 9.0);

        emit qGuiApp->screenRemoved(screenNamed("Fake C"));
        QVERIFY(!outputs.stage.isVisible());
        QCOMPARE(aspect("stage"), 1000.0 / 700.0);
    }

    // Theme mode's canvas takes the stage display's shape (#437). The shape is saved because the monitor may
    // be unplugged at the next launch. Saving it doesn't change which display the stage takes.
    void theStagesAspectIsKeptForTheNextLaunch()
    {
        saveChoice("stage", "Fake C");
        {
            Outputs outputs;
            QCOMPARE(outputs.controller.aspects().value("stage").toDouble(), 1000.0 / 700.0);
        }
        QSettings settings;
        settings.setValue("outputs/stage", "Unplugged");
        settings.setValue("outputs/stage-position", QPoint(3000, 0));
        Outputs waiting;
        QVERIFY(!waiting.stage.isVisible());
        QCOMPARE(waiting.controller.aspects().value("stage").toDouble(), 1000.0 / 700.0);
    }

    void aSavedAspectThatIsNotAShapeIsIgnored()
    {
        QSettings settings;
        settings.setValue("outputs/stage", "Unplugged");
        for (const QVariant &bad : {QVariant(0), QVariant(-1.5), QVariant("wide"), QVariant("nan"), QVariant("inf")}) {
            settings.setValue("outputs/stage-aspect", bad);
            Outputs waiting;
            QCOMPARE(waiting.controller.aspects().value("stage").toDouble(), 16.0 / 9.0);
        }
    }

    // Tiles of livestream-only lower thirds use this shape, and so does the livestream in a window.
    void theLivestreamsAspectIsKeptForTheNextLaunch()
    {
        saveChoice("livestream", "Fake C");
        {
            Outputs outputs;
            QCOMPARE(outputs.controller.aspects().value("livestream").toDouble(), 1000.0 / 700.0);
        }
        QSettings settings;
        settings.setValue("outputs/livestream", "Unplugged");
        settings.setValue("outputs/livestream-position", QPoint(3000, 0));
        Outputs waiting;
        QVERIFY(!waiting.livestream.isVisible());
        QCOMPARE(waiting.controller.aspects().value("livestream").toDouble(), 1000.0 / 700.0);
    }

    // The livestream output (#386) is used only once the operator gives it a display. A free display
    // isn't enough, because a church's spare display may be a lobby screen, not an encoder.
    void theLivestreamTakesNoDisplayUntilOneIsChosen()
    {
        saveChoice("audience", "Fake B");
        QSettings settings;
        settings.setValue("outputs/stage", "Unplugged");   // so Fake C is free
        settings.setValue("outputs/stage-position", QPoint(3000, 0));
        Outputs outputs;
        QVERIFY(!outputs.livestream.isVisible());
        QVERIFY(!outputs.controller.onDisplay().contains("livestream"));
        QVERIFY(!outputs.controller.chosen().contains("livestream"));
        QCOMPARE(outputs.controller.status().value("livestream").toString(),
                 QStringLiteral("Not in use: no display chosen"));
        // This isn't a warning. Nothing was chosen, so nothing is missing.
        QCOMPARE(outputs.controller.missingOutputs().size(), 1);   // the stage's
    }

    // The livestream's display is the one the operator window opened on. The livestream waits and
    // says why; it doesn't take another display as a stand-in, as the audience would (#456).
    void aLivestreamWhoseDisplayIsTheOperatorScreenWaits()
    {
        saveChoice("livestream", "Fake C");
        Outputs outputs("Fake C");
        QVERIFY(!outputs.livestream.isVisible());
        QCOMPARE(outputs.audience.screen()->name(), QStringLiteral("Fake A"));
        QCOMPARE(outputs.stage.screen()->name(), QStringLiteral("Fake B"));
        QCOMPARE(outputs.controller.status().value("livestream").toString(),
                 QStringLiteral("Waiting: chosen display is the operator screen"));
        const QVariantList missing = outputs.controller.missingOutputs();
        QCOMPARE(missing.size(), 1);
        QCOMPARE(missing[0].toMap().value("reason").toString(), QStringLiteral("its display is the operator screen"));
    }

    // Choosing a display shows the livestream there, and a relaunch puts it back. The stage had that
    // display, so the stage waits for one, as it would if two outputs picked the same display.
    void aLivestreamOnItsChosenDisplayIsPlacedThere()
    {
        {
            Outputs outputs;
            QCOMPARE(outputs.stage.screen()->name(), QStringLiteral("Fake C"));
            QSignalSpy placement(&outputs.controller, &OutputController::placementChanged);
            outputs.controller.assign("livestream", outputs.ref("Fake C"));
            QVERIFY(placement.count() > 0);
            QVERIFY(outputs.livestream.isVisible());
            QCOMPARE(outputs.livestream.screen()->name(), QStringLiteral("Fake C"));
            QVERIFY(outputs.controller.chosen().contains("livestream"));
            QCOMPARE(outputs.controller.assignments().value("livestream").toString(), outputs.ref("Fake C"));
            QVERIFY(!outputs.stage.isVisible());
        }
        Outputs later;
        QVERIFY(later.livestream.isVisible());
        QCOMPARE(later.livestream.screen()->name(), QStringLiteral("Fake C"));
    }

    // Choosing a display for one output saves only that choice, not the others' defaults. A later
    // launch then gives the audience whichever display is free at that time.
    void choosingOneOutputsDisplayLeavesTheOthersOnDefaults()
    {
        {
            Outputs outputs;
            outputs.controller.assign("livestream", outputs.ref("Fake C"));
            QCOMPARE(outputs.audience.screen()->name(), QStringLiteral("Fake B"));
        }
        Outputs later("Fake B");   // the operator window opens on B this time, so A is free
        QVERIFY(later.audience.isVisible());
        QCOMPARE(later.audience.screen()->name(), QStringLiteral("Fake A"));
        QCOMPARE(later.controller.assignments().value("audience").toString(), later.ref("Fake A"));
        QVERIFY(!later.controller.chosen().contains("audience"));
    }

    // Choosing None on the Displays page stops using the livestream output and forgets both its
    // display choice and its off state.
    // The stage had no choice of its own, so it takes the freed display again.
    void unassigningTheLivestreamHidesItAndForgetsTheChoice()
    {
        {
            Outputs outputs;
            outputs.controller.assign("livestream", outputs.ref("Fake C"));
            QVERIFY(outputs.livestream.isVisible());
            outputs.controller.setTurnedOff("livestream", true);
            outputs.controller.unassign("livestream");
            // If it stayed off, it would hide with the toolbar's pill and come back off, unseen,
            // with the next display.
            QVERIFY(outputs.controller.turnedOff().isEmpty());
            QVERIFY(!outputs.livestream.isVisible());
            QVERIFY(!outputs.controller.chosen().contains("livestream"));
            QCOMPARE(outputs.controller.status().value("livestream").toString(),
                     QStringLiteral("Not in use: no display chosen"));
            QCOMPARE(outputs.stage.screen()->name(), QStringLiteral("Fake C"));
            QVERIFY(outputs.stage.isVisible());
        }
        QVERIFY(!QSettings().contains("outputs/livestream"));
        Outputs later;
        QVERIFY(!later.livestream.isVisible());
    }

    // Like the other outputs, the livestream can be turned off (#422).
    void theLivestreamCanBeTurnedOff()
    {
        Outputs outputs;
        outputs.controller.setTurnedOff("livestream", true);
        QCOMPARE(outputs.controller.turnedOff(), QStringList{"livestream"});
    }

    // The audience output is on a stand-in display, so its pill reads as on, not waiting. The
    // Live Output preview's badge says the output is on a display. When the output is turned off,
    // its tooltip says the display shows black, because the output is still up on a display
    // people can see. See #456.
    void theToolbarPillShowsAnOutputOnAStandInDisplayAsOn()
    {
        saveChoice("audience", "Fake A");
        QQuickWindow *window = liveOperatorWindow();
        QCOMPARE(window->screen()->name(), QStringLiteral("Fake A"));
        QVERIFY(window->findChild<QQuickWindow *>("audienceOutput")->isVisible());
        QQuickItem *pill = item(window, "audienceOutputToggle");
        QVERIFY(!pill->property("waiting").toBool());
        QVERIFY(item(window, "previewDisplayBadge")->isVisible());

        m_live->clearAll();   // so it doesn't ask (#580)
        click(window, pill);
        auto *tip = window->findChild<QObject *>("audienceOutputTip");
        QTRY_VERIFY2(tip->property("text").toString().contains("showing black"),
                     qPrintable(tip->property("text").toString()));
    }

    // Tests what the Displays page's pickers and the toolbar's menus offer for each output, and which choice is current
    // (#572). Only the livestream offers None, because the other outputs take a free display.
    void anOutputsDisplayChoices()
    {
        saveChoice("audience", "Fake A");   // the operator's display, so the output is on a stand-in (#456)
        Outputs outputs;
        OutputController &controller = outputs.controller;
        const auto offered = [&](const char *role) {
            QStringList names;
            for (const QVariant &choice : controller.displayChoices().value(role).toList())
                names << choice.toMap().value("name").toString().left(6);
            return names;
        };
        const auto current = [&](const char *role) { return controller.displayChoice().value(role); };
        QCOMPARE(offered("audience"), (QStringList{"Fake B", "Fake C"}));
        QCOMPARE(offered("stage"), (QStringList{"Fake B", "Fake C"}));
        QCOMPARE(offered("livestream"), (QStringList{"None", "Fake B", "Fake C"}));
        QVERIFY(!current("audience").isValid());   // none of them, and not None either
        QCOMPARE(current("stage").toString(), outputs.ref("Fake C"));
        QVERIFY(current("livestream").isValid());
        QCOMPARE(current("livestream").toString(), QString());   // None

        // Which other output uses each display, also as a stand-in. The toolbar doesn't offer to take that display.
        const QString b = outputs.ref("Fake B"), c = outputs.ref("Fake C");
        const auto users = [&](const char *role) { return controller.otherDisplayUsers().value(role).toMap(); };
        QCOMPARE(users("audience"), (QVariantMap{{c, "Stage"}}));
        QCOMPARE(users("stage"), (QVariantMap{{b, "Audience"}}));
        QCOMPARE(users("livestream"), (QVariantMap{{b, "Audience"}, {c, "Stage"}}));
        controller.setTurnedOff("stage", true);   // it keeps its display, which shows black
        QCOMPARE(users("audience"), (QVariantMap{{c, "Stage"}}));
        controller.setTurnedOff("stage", false);

        QSignalSpy changed(&controller, &OutputController::placementChanged);
        controller.chooseDisplay("livestream", outputs.ref("Fake C"));
        QVERIFY(changed.size() > 0);
        QCOMPARE(current("livestream").toString(), outputs.ref("Fake C"));
        QVERIFY(current("stage").toString() != outputs.ref("Fake C"));
        QCOMPARE(outputs.livestream.screen()->name(), QStringLiteral("Fake C"));
        QCOMPARE(users("stage").value(c).toString(), "Livestream");
        controller.chooseDisplay("livestream", QString());
        QVERIFY(!controller.chosen().contains("livestream"));
        QCOMPARE(current("livestream").toString(), QString());
        QVERIFY(!outputs.livestream.isVisible());
    }

    // The pill's right-click menu moves the output to a free display, as the Displays page does (#572).
    void theToolbarPillsMenuMovesTheOutput()
    {
        QSettings settings;
        settings.setValue("outputs/stage", "Unplugged");   // so Fake C is free
        settings.setValue("outputs/stage-position", QPoint(3000, 0));
        QQuickWindow *window = liveOperatorWindow();
        auto *controller = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        const QQuickWindow *audience = window->findChild<QQuickWindow *>("audienceOutput");
        QCOMPARE(audience->screen()->name(), QStringLiteral("Fake B"));
        auto *menu = window->findChild<QObject *>("audienceOutputMenu");
        QObject *displays = openDisplayMenu(window);
        QVERIFY(displays);
        const QStringList entries = menuTexts(displays);
        QCOMPARE(entries.size(), 2);
        QVERIFY2(entries[0].startsWith("*Fake B") && entries[1].startsWith("Fake C"), qPrintable(entries.join(", ")));
        const QString other = controller->displays()[1].toMap().value("ref").toString();
        QVERIFY(clickCentre(window, popupItem(displays, "audienceOutputDisplay_" + other)));
        QTRY_COMPARE(audience->screen()->name(), QStringLiteral("Fake C"));
        QVERIFY(controller->chosen().contains("audience"));

        // Turn Off asks first, as the pill does, because something is live (#580).
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*item(window, "audienceOutputToggle")));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "audienceOutputTurn")));
        QTRY_VERIFY(window->findChild<QObject *>("audienceOffDialog")->property("opened").toBool());
        QCOMPARE(controller->turnedOff(), QStringList());
    }

    // The menu doesn't take a display from another output. That is one slip away during a service, so it's left to the
    // Displays page.
    void theToolbarPillsMenuTakesNoOutputsDisplay()
    {
        QQuickWindow *window = liveOperatorWindow();   // the stage is on Fake C
        auto *controller = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        const QString stageDisplay = controller->displays()[1].toMap().value("ref").toString();
        QObject *displays = openDisplayMenu(window);
        QVERIFY(displays);
        QQuickItem *taken = popupItem(displays, "audienceOutputDisplay_" + stageDisplay);
        QVERIFY(taken && !taken->isEnabled());
        const QString why = taken->property("toolTip").toString();
        QVERIFY2(why.contains("Stage") && why.contains("Settings \u2192 Displays"), qPrintable(why));
        QVERIFY(clickCentre(window, taken));
        QTest::qWait(50);   // nothing to wait for: show that nothing moves
        QCOMPARE(controller->assignments().value("stage").toString(), stageDisplay);
        QCOMPARE(window->findChild<QQuickWindow *>("audienceOutput")->screen()->name(), QStringLiteral("Fake B"));
    }

    // While the audience's display drops out and comes back, no output is on it. An open menu still doesn't offer it
    // to the stage, or the audience would lose it, also for the next launch.
    void theToolbarPillsMenuWaitsForTheDisplaysToSettle()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *controller = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        const QString audienceDisplay = controller->assignments().value("audience").toString();
        QObject *displays = openDisplayMenu(window, "stage");
        QVERIFY(displays);
        const QQuickItem *taken = popupItem(displays, "stageOutputDisplay_" + audienceDisplay);
        QVERIFY(taken && !taken->isEnabled());

        emit qGuiApp->screenRemoved(screenNamed("Fake B"));
        QVERIFY(controller->settling());
        QVERIFY(!controller->onDisplay().contains("audience"));
        QVERIFY(!taken->isEnabled());
        const QString why = taken->property("toolTip").toString();
        QVERIFY2(why.contains("changing"), qPrintable(why));

        QTRY_VERIFY(!controller->settling());
        QCOMPARE(controller->assignments().value("audience").toString(), audienceDisplay);
        QVERIFY(!taken->isEnabled());
        QVERIFY(taken->property("toolTip").toString().contains("Audience"));
    }

    // Opens the Display submenu in the right-click menu of the output's pill and returns it, or null.
    static QObject *openDisplayMenu(QQuickWindow *window, const QString &role = QStringLiteral("audience"))
    {
        auto *menu = window->findChild<QObject *>(role + "OutputMenu");
        auto *displays = window->findChild<QObject *>(role + "OutputDisplays");
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*item(window, role + "OutputToggle")));
        const auto opened = [](const QObject *m) { return QTest::qWaitFor([m] { return m->property("opened").toBool(); }); };
        return opened(menu) && clickCentre(window, submenuItem(menu, displays)) && opened(displays) ? displays : nullptr;
    }

    // On the Displays page, an output that is off and on a stand-in display shows black. Its
    // picker still offers to choose a display, because the operator screen can't be chosen.
    // See #456.
    void theDisplaysPageShowsAnOutputOnAStandInDisplayAsOn()
    {
        saveChoice("audience", "Fake A");
        QQuickWindow *window = liveOperatorWindow();
        m_live->clearAll();   // so it doesn't ask (#580)
        click(window, item(window, "audienceOutputToggle"));
        click(window, item(window, "outputDisplaySettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QTRY_VERIFY(findItem(settings->contentItem(), "displaysPane")->isVisible());
        QQuickItem *note = findItem(settings->contentItem(), "audienceOffNote");
        QQuickItem *picker = findItem(settings->contentItem(), "audienceDisplayChoice");
        QVERIFY(note && picker);
        QTRY_VERIFY(note->isVisible());
        const QString noteText = note->property("text").toString();
        QVERIFY2(noteText.contains("shows black") && !noteText.contains("no display"), qPrintable(noteText));
        QCOMPARE(picker->property("currentIndex").toInt(), -1);
        QCOMPARE(picker->property("displayText").toString(), QStringLiteral("Choose a display"));
    }

    // Shows every toolbar pill at its widest (#559) and narrows the window from wide to the smallest
    // size. Every item stays inside the window. The toolbar hides the app's name before it cuts the
    // title. It hides the Edit Stage… label before it cuts the title below 100 px, then the app's icon, then
    // the MIDI light's caption.
    void theToolbarFitsDownToTheSmallestWindow()
    {
        saveChoice("livestream", "Fake C");
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        const QStringList roles{"audience", "stage", "livestream"};
        for (const QString &role : roles)
            outputs->setTurnedOff(role, true);
        QQuickItem *midi = item(window, "midiActivityLight");
        const bool midiShown = midi->isVisible();   // hidden where the platform has no MIDI
        if (midiShown)
            click(window, midi);
        QStringList names{"modeShowButton", "modeEditButton", "modeReflowButton", "modeThemeButton",
                          "toolbarEditStageButton", "globalSearchField"};
        if (midiShown)
            names << "midiActivityLight";
        names << "audienceOutputToggle" << "stageOutputToggle" << "livestreamOutputToggle"
              << "outputDisplaySettings" << "toggleRightRail" << "toolbarClearAll";
        QQuickItem *toolbar = item(window, "operatorToolbar");
        QQuickItem *name = item(window, "toolbarBrandName");
        QQuickItem *title = item(window, "toolbarTitle");
        QQuickItem *icon = item(window, "toolbarBrandIcon");
        const auto editStageLabelled = [&] {
            return findItem(item(window, "toolbarEditStageButton"), "buttonLabel")->isVisible();
        };
        const auto resizeTo = [&](int width) {
            window->resize(width, 800);
            QTRY_COMPARE(qRound(toolbar->width()), width);
            window->grabWindow();   // runs the layouts' polish
        };
        const auto midiCaptioned = [&] { return !midiShown || midi->property("captionShown").toBool(); };
        const auto titleReadable = [&] { return title->width() >= qMin(100.0, title->implicitWidth()) - 0.5; };
        // Every control that the mode shows is inside the toolbar's margins and after the control before it.
        // Only the search field is narrower than its preferred width.
        const auto allFit = [&](const QString &where) {
            qreal right = 0;
            for (const QString &control : std::as_const(names)) {
                QQuickItem *shown = item(window, control);
                if (control == "toggleRightRail" && !shown->isVisible())
                    continue;   // Edit and Theme hide the rail
                const QRectF r = shown->mapRectToItem(toolbar, QRectF(0, 0, shown->width(), shown->height()));
                QVERIFY2(shown->isVisible() && r.left() >= right && r.right() <= toolbar->width() - 11.5
                             && (control == "globalSearchField" || r.width() >= shown->implicitWidth() - 0.5),
                         qPrintable(QStringLiteral("in %1 %2 is at %3..%4, the one before ends at %5")
                                        .arg(where, control).arg(r.left()).arg(r.right()).arg(right)));
                right = r.right();
            }
        };
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");

        for (int width = 1400; width >= window->minimumWidth(); width -= 20) {
            resizeTo(width);
            if (QTest::currentTestFailed())
                return;
            if (!dir.isEmpty() && (width == 1280 || width == 1080 || width == window->minimumWidth()))
                window->grabWindow().save(dir + QStringLiteral("/toolbar-all-off-%1.png").arg(width));
            allFit(QStringLiteral("a %1 px window").arg(width));
            if (QTest::currentTestFailed())
                return;
            const QByteArray at = "in a " + QByteArray::number(width) + " px window";
            QVERIFY2(!name->isVisible() || title->width() >= title->implicitWidth() - 0.5, at.constData());
            QVERIFY2(!name->isVisible() || editStageLabelled(), at.constData());
            QVERIFY2(!editStageLabelled() || titleReadable(), at.constData());
            QVERIFY2(!editStageLabelled() || icon->isVisible(), at.constData());
            QVERIFY2(!icon->isVisible() || midiCaptioned(), at.constData());
            QVERIFY2(width < 1400 || name->isVisible(), at.constData());
        }

        // The smallest window also has room for Clear All's tag, in every mode (#582).
        m_live->goToBlack();
        QTRY_VERIFY(item(window, "toolbarClearAllTag")->isVisible());
        item(window, "editView")->setProperty("available", true);
        for (const QString &mode : {"show", "edit", "reflow", "theme"}) {
            QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, mode)));
            QCOMPARE(window->property("mode").toString(), mode);
            window->grabWindow();
            allFit(QStringLiteral("%1 mode under black").arg(mode));
            if (!dir.isEmpty())
                window->grabWindow().save(dir + QStringLiteral("/toolbar-all-off-black-900-%1.png").arg(mode));
            if (QTest::currentTestFailed())
                return;
        }
        m_live->goToBlack();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));

        // With the outputs on and no livestream, the title is readable in the smallest window, and only the
        // Edit Stage… label and the app's name are hidden.
        outputs->unassign("livestream");
        for (const QString &role : roles)
            outputs->setTurnedOff(role, false);
        if (midiShown)
            click(window, midi);
        QTRY_VERIFY(!item(window, "livestreamOutputToggle")->isVisible());
        resizeTo(window->minimumWidth());
        QVERIFY(titleReadable() && icon->isVisible() && midiCaptioned());
        if (!dir.isEmpty())
            window->grabWindow().save(dir + "/toolbar-usual-900.png");
    }

    // The first-run setup (#353) offers each output's display, as the Displays page does.
    void theFirstRunSetupChoosesADisplay()
    {
        QSettings().remove("library/folder");
        QQuickWindow *window = loadOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        // No folder is chosen yet and the harness's library is already open, so the setup is at its displays step.
        QVERIFY(m_songs->library());
        location->openAtLaunch(m_dir.filePath("no library here"), m_dir.filePath("nor here"));
        QCOMPARE(location->step(), LibraryLocation::Step::ChooseDisplays);
        QTRY_VERIFY(window->findChild<QObject *>("firstRunDialog")->property("visible").toBool());

        choose(item(window, "stageDisplayChoice"), "Fake C");
        QTRY_COMPARE(window->findChild<QQuickWindow *>("stageOutput")->screen()->name(), QStringLiteral("Fake C"));
        QVERIFY(outputs->chosen().contains("stage"));
    }

    // Cmd+Shift+L turns the livestream output off and on (#386), as Cmd+Shift+1 and Cmd+Shift+2 do
    // for the other outputs.
    void cmdShiftLTurnsTheLivestreamOffAndOn()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        outputs->assign("livestream", outputs->displays().last().toMap().value("ref").toString());
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(outputs->turnedOff(), QStringList{"livestream"});
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(outputs->turnedOff().isEmpty());
    }

    // Holding one of these keys switches its output once, so the output doesn't flicker (#587).
    void aHeldOutputKeySwitchesItOnce_data()
    {
        QTest::addColumn<Qt::Key>("key");
        QTest::addColumn<QString>("role");
        QTest::newRow("audience") << Qt::Key_1 << QStringLiteral("audience");
        QTest::newRow("stage") << Qt::Key_2 << QStringLiteral("stage");
        QTest::newRow("livestream") << Qt::Key_L << QStringLiteral("livestream");
    }
    void aHeldOutputKeySwitchesItOnce()
    {
        QFETCH(Qt::Key, key);
        QFETCH(QString, role);
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        outputs->assign("livestream", outputs->displays().last().toMap().value("ref").toString());
        m_live->clearAll();   // so it doesn't ask (#580)
        holdKey(window, key, 3, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(outputs->turnedOff(), QStringList{role});
    }

    // When the livestream's display is unplugged, the operator window warns about it by name.
    void theBannerNamesAWaitingLivestream()
    {
        QSettings settings;
        settings.setValue("outputs/livestream", "Unplugged");
        settings.setValue("outputs/livestream-position", QPoint(3000, 0));
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "outputsWaiting");
        QTRY_VERIFY(banner->isVisible());
        QCOMPARE(banner->property("text").toString(),
                 QStringLiteral("Livestream isn't showing: its display isn't connected."));
    }

private:
    BackgroundPlayer *player() const
    {
        return m_engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
    }
};

QTEST_MAIN(OutputDisplaysTest)
#include "tst_outputdisplays.moc"

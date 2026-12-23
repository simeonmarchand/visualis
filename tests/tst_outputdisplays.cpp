#include "operatorharness.h"
#include "background/backgroundplayer.h"
#include "library/librarylocation.h"
#include "live/songusagerecorder.h"
#include "live/songusagestore.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/performancestats.h"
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

    // Only the audience's shape is saved for the next launch.
    void theStagesAspectIsNotKeptForTheNextLaunch()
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
        QCOMPARE(waiting.controller.aspects().value("stage").toDouble(), 16.0 / 9.0);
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
    // title, and it hides the Edit Stage… label last.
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
                          "toolbarTemplatesButton", "toolbarEditStageButton", "globalSearchField"};
        if (midiShown)
            names << "midiActivityLight";
        names << "audienceOutputToggle" << "stageOutputToggle" << "livestreamOutputToggle"
              << "outputDisplaySettings" << "toolbarClearAll" << "toggleRightRail";
        QQuickItem *toolbar = item(window, "operatorToolbar");
        QQuickItem *name = item(window, "toolbarBrandName");
        QQuickItem *title = item(window, "toolbarTitle");
        const auto labelled = [&](const char *button) { return findItem(item(window, button), "buttonLabel")->isVisible(); };
        const auto resizeTo = [&](int width) {
            window->resize(width, 800);
            QTRY_COMPARE(qRound(toolbar->width()), width);
            window->grabWindow();   // runs the layouts' polish
        };
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");

        for (int width = 1400; width >= window->minimumWidth(); width -= 20) {
            resizeTo(width);
            if (QTest::currentTestFailed())
                return;
            if (!dir.isEmpty() && (width == 1280 || width == 1080 || width == window->minimumWidth()))
                window->grabWindow().save(dir + QStringLiteral("/toolbar-all-off-%1.png").arg(width));
            qreal right = 0;
            for (const QString &control : names) {
                QQuickItem *shown = item(window, control);
                const QRectF r = shown->mapRectToItem(toolbar, QRectF(0, 0, shown->width(), shown->height()));
                QVERIFY2(shown->isVisible() && r.left() >= right && r.right() <= toolbar->width()
                             && (control == "globalSearchField" || r.width() >= shown->implicitWidth() - 0.5),
                         qPrintable(QStringLiteral("in a %1 px window %2 is at %3..%4, the one before ends at %5")
                                        .arg(width).arg(control).arg(r.left()).arg(r.right()).arg(right)));
                right = r.right();
            }
            const QByteArray at = "in a " + QByteArray::number(width) + " px window";
            QVERIFY2(!name->isVisible() || title->width() >= title->implicitWidth() - 0.5, at.constData());
            QVERIFY2(!name->isVisible() || labelled("toolbarTemplatesButton"), at.constData());
            QVERIFY2(!labelled("toolbarTemplatesButton") || labelled("toolbarEditStageButton"), at.constData());
            QVERIFY2(width < 1400 || name->isVisible(), at.constData());
        }

        // With the outputs on and no livestream, the smallest window has room for the label.
        outputs->unassign("livestream");
        for (const QString &role : roles)
            outputs->setTurnedOff(role, false);
        if (midiShown)
            click(window, midi);
        QTRY_VERIFY(!item(window, "livestreamOutputToggle")->isVisible());
        resizeTo(window->minimumWidth());
        QVERIFY(labelled("toolbarEditStageButton"));
        if (!dir.isEmpty())
            window->grabWindow().save(dir + "/toolbar-usual-900.png");
    }

    // On the Displays page (#386), the operator puts the livestream output on a display, sets how it
    // looks, and takes it off again with None. The toolbar's Livestream pill shows only while the
    // livestream output has a display.
    void theLivestreamIsSetUpOnTheDisplaysPage()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        auto *look = m_engine->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook");
        auto *livestream = window->findChild<QQuickWindow *>("livestreamOutput");
        QQuickItem *pill = item(window, "livestreamOutputToggle");
        QVERIFY(livestream && !livestream->isVisible());
        QVERIFY(!pill->isVisible());

        click(window, item(window, "outputDisplaySettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QQuickItem *pane = findItem(settings->contentItem(), "displaysPane");
        QTRY_VERIFY(pane->isVisible());
        QQuickItem *picker = findItem(pane, "livestreamDisplayChoice");
        QVERIFY(picker);
        QCOMPARE(picker->property("displayText").toString(), QStringLiteral("None"));

        choose(picker, "Fake C");
        QTRY_VERIFY(livestream->isVisible());
        QCOMPARE(livestream->screen()->name(), QStringLiteral("Fake C"));
        QVERIFY(outputs->chosen().contains("livestream"));
        QTRY_VERIFY(pill->isVisible());
        QVERIFY(picker->property("displayText").toString().startsWith("Fake C"));

        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "livestreamBackground"), "activated", Q_ARG(int, 1)));
        QVERIFY(look->keyed());
        auto *dialog = pane->findChild<QObject *>("livestreamKeyColorDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(findItem(pane, "livestreamKeyColor")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "livestreamKeyColor"), "clicked"));
        dialog->setProperty("selectedColor", QColor("#00b140"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(look->keyColor(), QStringLiteral("#00B140"));
        // When off, it shows the key color, not black. OutputPicture draws offColor, which tst_outputs
        // checks.
        QCOMPARE(findItem(livestream->contentItem(), "outputPicture")->property("offColor").value<QColor>(), QColor("#00B140"));

        QQuickItem *lyrics = findItem(pane, "livestreamLyrics");
        QVERIFY(lyrics->property("checked").toBool());
        click(settings, lyrics);
        QVERIFY(!look->showsLyrics());
        QVERIFY(!lyrics->property("checked").toBool());

        click(window, pill);
        QTRY_COMPARE(outputs->turnedOff(), QStringList{"livestream"});

        choose(picker, "None");
        QTRY_VERIFY(!livestream->isVisible());
        QVERIFY(!outputs->chosen().contains("livestream"));
        QTRY_VERIFY(!pill->isVisible());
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
        location->openAtLaunch(m_dir.filePath("no library here"));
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

    // The Test pattern row (#426) on the Displays page puts a pattern up on the chosen output. None
    // ends it. Nothing is live, so the page doesn't ask.
    void aTestPatternIsPutUpFromTheDisplaysPage()
    {
        QQuickWindow *settings = openDisplaysPage(serviceOperatorWindow());
        QQuickItem *kind = findItem(settings->contentItem(), "testPatternChoice");
        QQuickItem *output = findItem(settings->contentItem(), "testPatternOutput");
        QVERIFY(kind && output);
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("None"));
        QCOMPARE(output->property("displayText").toString(), QStringLiteral("All outputs"));

        choose(output, "Stage");
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        choose(kind, "Color bars");
        QCOMPARE(testPattern()->kind(), TestPattern::ColorBars);
        QCOMPARE(testPattern()->coveredRoles(), QStringList{"stage"});
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("Color bars"));
        choose(output, "All outputs");   // moves the one that's up
        QCOMPARE(testPattern()->coveredRoles().size(), 3);
        choose(kind, "None");
        QCOMPARE(testPattern()->kind(), TestPattern::None);
    }

    // Identify is for telling displays apart, so it names the output and its display.
    void theIdentifyPatternNamesTheOutputAndItsDisplay()
    {
        QQuickWindow *window = liveOperatorWindow();
        testPattern()->choose(TestPattern::Identify, "");
        for (const auto &[role, title, display] : {std::tuple{"audienceOutput", "Audience", "Fake B"},
                                                   std::tuple{"stageOutput", "Stage", "Fake C"}}) {
            QQuickItem *pattern = item(window->findChild<QQuickWindow *>(role), "testPattern");
            QCOMPARE(pattern->property("outputName").toString(), QLatin1String(title));
            QCOMPARE(pattern->property("displayName").toString(), QLatin1String(display));
        }
    }

    // A slide is live, so the page asks first. Cancel changes nothing.
    void aTestPatternOverALiveSlideAsksFirst()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = openDisplaysPage(window);
        QQuickItem *kind = findItem(settings->contentItem(), "testPatternChoice");
        auto *question = settings->findChild<QObject *>("testPatternQuestion");
        QVERIFY(kind && question);

        choose(kind, "White");
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("message").toString(),
                 QStringLiteral("The audience and stage will see the pattern instead of what's on now."));
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        QVERIFY(QMetaObject::invokeMethod(question, "reject"));
        QTRY_VERIFY(!question->property("visible").toBool());
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("None"));

        choose(kind, "White");
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(testPattern()->kind(), TestPattern::White);
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("White"));
    }

    // The question would keep blocking the output keys, so going back to the operator window closes it
    // unanswered. A pattern that's up already stays up until the operator acts.
    void goingBackToTheOperatorWindowClosesTheQuestion()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = openDisplaysPage(window);
        QVERIFY(QTest::qWaitForWindowActive(settings));
        testPattern()->choose(TestPattern::White, "stage");
        choose(findItem(settings->contentItem(), "testPatternOutput"), "Audience");
        auto *question = settings->findChild<QObject *>("testPatternQuestion");
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(dialogOpen(window));

        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_VERIFY(!question->property("visible").toBool());
        QCOMPARE(testPattern()->kind(), TestPattern::White);
        QCOMPARE(testPattern()->coveredRoles(), QStringList{"stage"});
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Closing Settings ends the pattern and closes an unanswered question.
    void closingSettingsEndsTheTestPattern()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = openDisplaysPage(window);
        QQuickItem *kind = findItem(settings->contentItem(), "testPatternChoice");
        auto *question = settings->findChild<QObject *>("testPatternQuestion");
        QVERIFY(kind && question);
        testPattern()->choose(TestPattern::Identify, "stage");
        choose(kind, "White");   // the stage is covered already, so this one has no question
        QCOMPARE(testPattern()->kind(), TestPattern::White);
        choose(findItem(settings->contentItem(), "testPatternOutput"), "Audience");
        QTRY_VERIFY(question->property("opened").toBool());

        settings->close();
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        QTRY_VERIFY(!question->property("visible").toBool());
    }

    // While a pattern is up, the operator window shows a banner with a Stop button. The preview's
    // badge also shows the pattern for an output it covers.
    void theOperatorWindowSaysATestPatternIsUp()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "testPatternBanner");
        QQuickItem *badge = item(window, "previewDisplayBadge");
        const auto badgeText = [badge] { return badge->property("text").toString(); };
        QVERIFY(!banner->isVisible());
        QCOMPARE(badgeText(), QStringLiteral("Display"));

        testPattern()->choose(TestPattern::ColorBars, "stage");
        QTRY_VERIFY(banner->isVisible());
        QCOMPARE(banner->property("text").toString(), QStringLiteral("The Color bars test pattern is up on Stage."));
        QCOMPARE(badgeText(), QStringLiteral("Display"));   // the preview shows the audience
        testPattern()->choose(TestPattern::ColorBars, "");
        QCOMPARE(badgeText(), QStringLiteral("Test pattern"));
        QVERIFY(badge->isVisible());
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        outputs->setTurnedOff("audience", true);   // an output that's off shows no pattern
        QCOMPARE(badgeText(), QStringLiteral("Off"));
        outputs->setTurnedOff("audience", false);

        // Wait for the banner's layout. Before that, the button is outside the banner and a click misses.
        QQuickItem *stop = item(window, "testPatternStop");
        const auto inScene = [](const QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
        QTRY_VERIFY(!inScene(stop).isEmpty() && inScene(banner).contains(inScene(stop)));
        click(window, stop);
        QTRY_COMPARE(testPattern()->kind(), TestPattern::None);
        QTRY_VERIFY(!banner->isVisible());
        QCOMPARE(badgeText(), QStringLiteral("Display"));
    }

    // The checkbox on the Displays page (#425) turns the performance statistics on and off.
    void thePerformanceStatisticsAreTurnedOnFromTheDisplaysPage()
    {
        QQuickWindow *settings = openDisplaysPage(serviceOperatorWindow());
        QQuickItem *box = findItem(settings->contentItem(), "performanceStatsOn");
        QVERIFY(box);
        QVERIFY(!box->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(box, "click"));
        QVERIFY(performanceStats()->on());
        QVERIFY(QMetaObject::invokeMethod(box, "click"));
        QVERIFY(!performanceStats()->on());
        performanceStats()->setOn(true);   // the checkbox still follows the switch
        QVERIFY(box->property("checked").toBool());
    }

    // The audience sees the statistics, so the operator window says that they're on and has a button that
    // turns them off.
    void theOperatorWindowSaysThePerformanceStatisticsAreOn()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "performanceStatsBanner");
        QVERIFY(!banner->isVisible());
        performanceStats()->setOn(true);
        QTRY_VERIFY(banner->isVisible());

        // Wait for the banner's layout. Before that, the button is outside the banner and a click misses.
        QQuickItem *off = item(window, "performanceStatsOff");
        const auto inScene = [](const QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
        QTRY_VERIFY(!inScene(off).isEmpty() && inScene(banner).contains(inScene(off)));
        click(window, off);
        QTRY_VERIFY(!performanceStats()->on());
        QTRY_VERIFY(!banner->isVisible());
    }

    // Clear All is the panic action, so it ends a pattern even with nothing live under it. Its buttons
    // don't look idle while a pattern is up.
    void clearAllEndsATestPattern()
    {
        QQuickWindow *window = liveOperatorWindow();
        m_live->clearAll();
        QQuickItem *toolbarButton = item(window, "toolbarClearAll");
        QQuickItem *railButton = item(window, "clearAllButton");
        QTRY_VERIFY(!toolbarButton->property("active").toBool() && !railButton->property("layerActive").toBool());

        testPattern()->choose(TestPattern::White, "stage");
        QVERIFY(toolbarButton->property("active").toBool());
        QVERIFY(railButton->property("layerActive").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(testPattern()->kind(), TestPattern::None);
        QVERIFY(!toolbarButton->property("active").toBool());
        QVERIFY(!railButton->property("layerActive").toBool());
    }

    // Every way to quit asks first while something is live (#580), and an unanswered question closes no
    // output. This test never answers Quit. tst_airquestions covers that answer.
    void everyWayToQuitAsksFirst_data()
    {
        QTest::addColumn<QString>("way");
        for (const char *way : {"menu", "window", "system"})
            QTest::newRow(way) << QString::fromLatin1(way);
    }
    void everyWayToQuitAsksFirst()
    {
        QFETCH(QString, way);
        QQuickWindow *window = liveOperatorWindow();
        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        QObject *question = window->findChild<QObject *>("quitDialog");
        QVERIFY(question && audience->isVisible());
        if (way == "menu") {
            auto *action = window->findChild<QObject *>("quitAction");
            QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        } else if (way == "window") {
            QVERIFY(!window->close());
        } else {   // as the Dock sends it
            QEvent quit(QEvent::Quit);
            QCoreApplication::sendEvent(qApp, &quit);
            QVERIFY(!quit.isAccepted());
        }
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Quit while \"Amazing Grace\" is on screen?"));
        QVERIFY(window->isVisible() && audience->isVisible());
        saveSnapshot(window, "quit");

        QTest::keyClick(window, Qt::Key_Return);   // Cancel is the default
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(window->isVisible() && audience->isVisible());
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(!m_live->textCleared());
    }

    // The service goes on while a question is open (#580), even if the operator was typing.
    void theLiveKeysWorkWhileAQuestionIsOpen()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *question = window->findChild<QObject *>("quitDialog");
        const auto ask = [&] {
            window->close();
            return QTest::qWaitFor([question] { return question->property("opened").toBool(); });
        };
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(window->property("editingText").toBool());
        QVERIFY(ask());

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_PageDown);   // as a clicker
        QCOMPARE(m_live->slideIndex(), 2);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(m_live->cover(), visualis::LiveState::Cover::Black);
        QVERIFY(question->property("visible").toBool());   // the stage still shows the slide
        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(m_live->cover(), visualis::LiveState::Cover::None);

        // Esc is the question's, so it doesn't clear the screen.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(!m_live->textCleared());

        // The text follows what's live, and the question closes once nothing is.
        QVERIFY(ask());
        QVERIFY(m_songs->createFromPaste("Joy to the World", kLyrics));
        QVERIFY(m_songs->goLive(0));
        QCOMPARE(question->property("title").toString(), QStringLiteral("Quit while \"Joy to the World\" is on screen?"));
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(m_live->textCleared());
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(window->isVisible());
    }

    // With an output's window in front, Esc and Return still belong to the question.
    void anOutputsWindowCancelsTheQuestionToo()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        QObject *question = window->findChild<QObject *>("quitDialog");
        for (Qt::Key key : {Qt::Key_Escape, Qt::Key_Return}) {
            window->close();
            QTRY_VERIFY(question->property("opened").toBool());
            audience->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(audience));
            QTest::keyClick(audience, Qt::Key_Space);
            QTest::keyClick(audience, key);
            QTRY_VERIFY(!question->property("visible").toBool());
            QVERIFY(!m_live->textCleared());
        }
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // The pill, the key and the Displays page each ask before the audience goes dark (#580). Turning it back
    // on doesn't ask, and the stage never does.
    void turningTheAudienceOffAsksFirst_data()
    {
        QTest::addColumn<QString>("way");
        for (const char *way : {"pill", "key", "settings"})
            QTest::newRow(way) << QString::fromLatin1(way);
    }
    void turningTheAudienceOffAsksFirst()
    {
        QFETCH(QString, way);
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        QQuickWindow *settings = way == "settings" ? openDisplaysPage(window) : nullptr;
        QObject *question = settings ? settings->findChild<QObject *>("displaysAudienceOffDialog")
                                     : window->findChild<QObject *>("audienceOffDialog");
        QVERIFY(question);
        const auto toggle = [&](const QString &role) {
            if (way == "pill")
                click(window, item(window, role + "OutputToggle"));
            else if (way == "key")
                QTest::keyClick(window, role == "audience" ? Qt::Key_1 : Qt::Key_2, Qt::ControlModifier | Qt::ShiftModifier);
            else
                QMetaObject::invokeMethod(findItem(settings->contentItem(), role + "OnOffButton"), "clicked");
        };
        toggle("stage");
        QTRY_COMPARE(outputs->turnedOff(), QStringList{"stage"});
        QVERIFY(!question->property("visible").toBool());

        toggle("audience");
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(outputs->turnedOff(), QStringList{"stage"});
        const QString message = question->property("message").toString();
        QVERIFY2(message.startsWith("\"Amazing Grace\" is on screen."), qPrintable(message));
        saveSnapshot(settings ? settings : window, "audience-off-" + way);
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(outputs->turnedOff(), (QStringList{"stage", "audience"}));
        QTRY_VERIFY(!question->property("visible").toBool());

        toggle("audience");
        QTRY_COMPARE(outputs->turnedOff(), QStringList{"stage"});
        QVERIFY(!question->property("visible").toBool());
    }

private:
    BackgroundPlayer *player() const
    {
        return m_engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
    }

    PerformanceStats *performanceStats() const
    {
        return m_engine->singletonInstance<PerformanceStats *>("Visualis.Ui", "PerformanceStats");
    }

    TestPattern *testPattern() const
    {
        return m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
    }

    static QQuickWindow *openDisplaysPage(QQuickWindow *window)
    {
        click(window, item(window, "outputDisplaySettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        if (!QTest::qWaitFor([settings] { return findItem(settings->contentItem(), "displaysPane")->isVisible(); }))
            qFatal("the Displays page didn't open");
        return settings;
    }

    // Picks the entry whose label starts with `label`, as the operator would.
    static void choose(QQuickItem *picker, const QString &label)
    {
        const int count = picker->property("count").toInt();
        for (int i = 0; i < count; ++i) {
            QString text;
            QMetaObject::invokeMethod(picker, "textAt", Q_RETURN_ARG(QString, text), Q_ARG(int, i));
            if (text.startsWith(label)) {
                picker->setProperty("currentIndex", i);
                QVERIFY(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, i)));
                return;
            }
        }
        QFAIL(qPrintable("no entry " + label));
    }};

QTEST_MAIN(OutputDisplaysTest)
#include "tst_outputdisplays.moc"

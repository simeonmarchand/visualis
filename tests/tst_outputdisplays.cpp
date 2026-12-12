#include "operatorharness.h"
#include "output/outputcontroller.h"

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

// Saves `role`'s display choice, as the Displays page would have in an earlier session.
void saveChoice(const QString &role, const QString &screen)
{
    QSettings settings;
    settings.setValue("outputs/" + role, screen);   // offscreen displays are known by name
    settings.setValue("outputs/" + role + "-position", screenNamed(screen)->geometry().topLeft());
}

// An OutputController with the operator window on display A and both output windows, without QML.
struct Outputs
{
    QQuickWindow operatorWindow;
    QQuickWindow audience;
    QQuickWindow stage;
    OutputController controller;

    Outputs()
    {
        operatorWindow.setScreen(screenNamed("Fake A"));
        controller.setOperatorWindow(&operatorWindow);
        controller.addOutput("audience", &audience);
        controller.addOutput("stage", &stage);
    }

    // The ref the Displays page offers for the display named `name`.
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

// Runs on the offscreen platform with three displays side by side (fixtures/displays/three-displays.json):
// A, where the operator window opens, then B and C. Each output can go on a display of its own.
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

    // #456: the audience's chosen display is the operator's, so it's on a stand-in display. It's
    // on a display, but the Displays page's picker has nothing to show as chosen.
    void anOutputOnAStandInDisplayIsPlacedButNotAssigned()
    {
        saveChoice("audience", "Fake A");
        Outputs outputs;
        QVERIFY(outputs.controller.onDisplay().contains("audience"));
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QVERIFY(outputs.audience.isVisible());
        QCOMPARE(outputs.audience.screen()->name(), QStringLiteral("Fake B"));
    }

    // The audience's display was unplugged before launch, so it waits for it.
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

    // An unplugged display's output hides at once, without waiting for the displays to settle,
    // and stops counting as on a display then too, not 2 s later. The Displays page's picker
    // stops showing the unplugged display as chosen at the same time.
    void anUnpluggedDisplaysOutputIsNotPlacedAtOnce()
    {
        Outputs outputs;
        QVERIFY(outputs.audience.isVisible());
        QSignalSpy changed(&outputs.controller, &OutputController::placementChanged);
        // Says it's gone without removing it: the offscreen platform can't unplug a display.
        emit qGuiApp->screenRemoved(screenNamed("Fake B"));
        QCOMPARE(changed.count(), 1);
        QVERIFY(!outputs.audience.isVisible());
        QCOMPARE(outputs.controller.onDisplay(), QStringList{"stage"});   // on C still
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QCOMPARE(outputs.controller.status().value("audience").toString(),
                 QStringLiteral("Waiting: display not connected"));
    }

    // #456: the audience is on a stand-in display, so its pill reads as on, not waiting, and the
    // Live Output preview's badge says it's on a display. Turned off, its tooltip says the display
    // shows black: it's up on a display people can see.
    void theToolbarPillShowsAnOutputOnAStandInDisplayAsOn()
    {
        saveChoice("audience", "Fake A");
        QQuickWindow *window = liveOperatorWindow();
        QCOMPARE(window->screen()->name(), QStringLiteral("Fake A"));
        QVERIFY(window->findChild<QQuickWindow *>("audienceOutput")->isVisible());
        QQuickItem *pill = item(window, "audienceOutputToggle");
        QVERIFY(!pill->property("waiting").toBool());
        QVERIFY(item(window, "previewDisplayBadge")->isVisible());

        click(window, pill);
        auto *tip = window->findChild<QObject *>("audienceOutputTip");
        QTRY_VERIFY2(tip->property("text").toString().contains("showing black"),
                     qPrintable(tip->property("text").toString()));
    }

    // #456: on the Displays page, an output on a stand-in display that's off shows black, while
    // its picker still offers to choose a display, since the operator screen can't be chosen.
    void theDisplaysPageShowsAnOutputOnAStandInDisplayAsOn()
    {
        saveChoice("audience", "Fake A");
        QQuickWindow *window = liveOperatorWindow();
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
};

QTEST_MAIN(OutputDisplaysTest)
#include "tst_outputdisplays.moc"

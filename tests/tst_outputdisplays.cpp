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
        QCOMPARE(outputs.controller.placedOn().value("audience").toString(), b);
        QVERIFY(outputs.audience.isVisible());
    }

    // #456: the audience's chosen display is the operator's, so it's on a stand-in display. It's
    // on a display, but the Displays page's picker has nothing to show as chosen.
    void anOutputOnAStandInDisplayIsPlacedButNotAssigned()
    {
        saveChoice("audience", "Fake A");
        Outputs outputs;
        QCOMPARE(outputs.controller.placedOn().value("audience").toString(), outputs.ref("Fake B"));
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QVERIFY(outputs.audience.isVisible());
    }

    // The audience's display was unplugged before launch, so it waits for it.
    void anOutputWaitingForItsDisplayIsNotPlaced()
    {
        QSettings settings;
        settings.setValue("outputs/audience", "Unplugged");
        settings.setValue("outputs/audience-position", QPoint(3000, 0));
        Outputs outputs;
        QCOMPARE(outputs.controller.placedOn().value("audience").toString(), QString());
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QVERIFY(!outputs.audience.isVisible());
    }

    // An unplugged display's output hides at once, without waiting for the displays to settle,
    // and stops counting as on a display then too, not 2 s later.
    void anUnpluggedDisplaysOutputIsNotPlacedAtOnce()
    {
        Outputs outputs;
        QVERIFY(outputs.audience.isVisible());
        QSignalSpy changed(&outputs.controller, &OutputController::placementChanged);
        // Says it's gone without removing it: the offscreen platform can't unplug a display.
        emit qGuiApp->screenRemoved(screenNamed("Fake B"));
        QCOMPARE(changed.count(), 1);
        QVERIFY(!outputs.audience.isVisible());
        QCOMPARE(outputs.controller.placedOn().value("audience").toString(), QString());
        QCOMPARE(outputs.controller.assignments().value("audience").toString(), QString());
        QVERIFY(outputs.controller.placedOn().value("stage").toString() != QString());   // on C still
    }
};

QTEST_MAIN(OutputDisplaysTest)
#include "tst_outputdisplays.moc"

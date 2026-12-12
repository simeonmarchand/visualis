#include "operatorharness.h"

#include <QQmlIncubationController>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

namespace {

// Incubates only when the test asks, so a test can stop a delegate partway through being built.
class HeldIncubation : public QQmlIncubationController
{
public:
    ~HeldIncubation()
    {
        while (incubatingObjectCount() > 0)   // the engine outlives this; leave it nothing pending
            incubateFor(5);
    }
};

} // namespace

// OperatorHarness's own helpers, where they rely on how Qt Quick builds views.
class OperatorHarnessTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // #328: the list builds rows past the visible area a step at a time, and a row still being
    // built already has its name, at y 0. With incubation held, the test stops one there.
    // placedItem doesn't return it until it's built and in its place.
    void aRowStillBeingBuiltIsNotPlaced()
    {
        HeldIncubation held;
        m_engine->setIncubationController(&held);   // before the window, which sets one only if none is set
        QVERIFY(m_services->createService("Sunday"));
        for (int i = 0; i < 60; ++i)   // all headers, so serviceItem<N> is list row N
            QVERIFY(m_services->addHeader(m_services->openId(), QStringLiteral("Header %1").arg(i)));
        QQuickWindow *window = loadOperatorWindow();
        QQuickItem *list = item(window, "serviceItems");
        if (!QTest::qWaitFor([&] { return held.incubatingObjectCount() > 0; }))   // the rows past the fold
            QSKIP("Qt built every row synchronously, so no row can be caught half-built");

        // Not row 0. Row 0 really sits at y 0, so the test couldn't tell a half-built row from a
        // placed one.
        const QString prefix = QStringLiteral("serviceItem");
        int index = -1;
        for (int step = 0; step < 10000 && index < 0 && held.incubatingObjectCount() > 0; ++step) {
            held.incubateFor(0);
            forEachItem(list, [&](QQuickItem *row) {
                bool isRow = false;
                const int n = row->objectName().startsWith(prefix) ? row->objectName().mid(prefix.size()).toInt(&isRow) : 0;
                if (index < 0 && isRow && n > 0 && row->y() == 0 && !placedItem(list, n))
                    index = n;
            });
        }
        if (index < 0)
            QSKIP("Qt placed every row before naming it, so no row was caught half-built");

        QTest::qWait(100);
        QVERIFY(!placedItem(list, index));   // still held, so still not placed

        while (held.incubatingObjectCount() > 0)
            held.incubateFor(5);
        QQuickItem *placed = placedItem(list, index);
        QVERIFY(placed);
        QVERIFY(placed->y() > 0);
    }
};

QTEST_MAIN(OperatorHarnessTest)
#include "tst_operatorharness.moc"

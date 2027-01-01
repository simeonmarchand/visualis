#include "ui/secondclickfilter.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStyleHints>
#include <QtTest>

#include "quickitems.h"

namespace {

// A SecondClickFilter on an unshown window, and a record of the mouse events that get past it.
class FilterRig : public QObject
{
public:
    FilterRig()
    {
        window.installEventFilter(this);   // installed first, so it runs after the guard
        item.setParentItem(window.contentItem());
        filter.setItem(&item);
    }

    // Sends a mouse event stamped `ms` at `at`. Returns whether it got past the filter.
    bool send(QEvent::Type type, QPointF at, quint64 ms, Qt::MouseButton button = Qt::LeftButton,
              Qt::MouseButtons held = Qt::NoButton)
    {
        QMouseEvent event(type, at, at, at, button, held, Qt::NoModifier);
        event.setTimestamp(ms);
        const qsizetype before = through;
        QCoreApplication::sendEvent(&window, &event);
        return through > before;
    }
    bool press(QPointF at, quint64 ms) { return send(QEvent::MouseButtonPress, at, ms, Qt::LeftButton, Qt::LeftButton); }
    bool release(QPointF at, quint64 ms) { return send(QEvent::MouseButtonRelease, at, ms); }

    // Opens the popup, clicks `at` with the press stamped `ms`, and closes the popup, which arms
    // the guard. Returns whether both events got past the filter.
    [[nodiscard]] bool armAt(QPointF at, quint64 ms)
    {
        filter.setOpen(true);
        const bool through = press(at, ms) && release(at, ms + 5);
        filter.setOpen(false);
        return through;
    }

    QQuickWindow window;
    QQuickItem item;
    SecondClickFilter filter;
    qsizetype through = 0;

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->isPointerEvent())
            ++through;
        return false;
    }
};

} // namespace

// Tests SecondClickFilter alone. SecondClickGuard (#464) uses it as its event filter.
// tst_uicomponents double-clicks the popups that declare the guard.
class SecondClickFilterTest : public QObject
{
    Q_OBJECT

private slots:
    // A press is a second click under Qt's double-click rule. It comes within the interval of the
    // press recorded while the popup was open, and within the distance of it on each axis.
    void secondClickFilterFollowsQtsDoubleClickRule_data()
    {
        QTest::addColumn<QString>("moved");   // the axis the second press moves along, if any
        QTest::addColumn<int>("pastDistance");
        QTest::addColumn<int>("after");       // ms after the first press
        QTest::addColumn<bool>("swallowed");
        QTest::newRow("same spot") << "" << 0 << 10 << true;
        QTest::newRow("at the distance on x") << "x" << 0 << 10 << true;
        QTest::newRow("past the distance on x") << "x" << 1 << 10 << false;
        QTest::newRow("at the distance on y") << "y" << 0 << 10 << true;
        QTest::newRow("past the distance on y") << "y" << 1 << 10 << false;
        QTest::newRow("just within the interval") << "" << 0 << 399 << true;
        QTest::newRow("at the interval") << "" << 0 << 400 << false;
        QTest::newRow("stamped before the first press") << "" << 0 << -100 << false;
    }

    void secondClickFilterFollowsQtsDoubleClickRule()
    {
        QFETCH(QString, moved);
        QFETCH(int, pastDistance);
        QFETCH(int, after);
        QFETCH(bool, swallowed);
        const auto restore = useDoubleClickInterval(400);
        const int distance = QGuiApplication::styleHints()->mouseDoubleClickDistance();
        const QPointF at(100, 100);
        const QPointF offset = moved == u"x"   ? QPointF(distance + pastDistance, 0)
                               : moved == u"y" ? QPointF(0, distance + pastDistance)
                                               : QPointF();
        FilterRig rig;
        QVERIFY(rig.armAt(at, 1000));

        QCOMPARE(!rig.press(at + offset, 1000 + after), swallowed);
    }

    // Right-clicks pass, and they don't disarm the guard. A left second click after a right-click
    // is still swallowed, and so is the third press of a triple-click.
    void secondClickFilterPassesRightClicksAndSwallowsATripleClick()
    {
        const auto restore = useDoubleClickInterval(400);
        const QPointF at(100, 100);
        FilterRig rig;
        QVERIFY(rig.armAt(at, 1000));

        QVERIFY(rig.send(QEvent::MouseButtonPress, at, 1010, Qt::RightButton, Qt::RightButton));
        QVERIFY(rig.send(QEvent::MouseButtonRelease, at, 1015, Qt::RightButton));
        QVERIFY(!rig.press(at, 1020));
        QVERIFY(!rig.release(at, 1025));
        QVERIFY(!rig.press(at, 1030));
        QVERIFY(!rig.release(at, 1035));
    }

    // The double-click, moves and left release of a swallowed press are swallowed with it. A right
    // release passes. Moves and double-clicks pass when no press is swallowed.
    void secondClickFilterSwallowsOnlyWhatFollowsASwallowedPress()
    {
        const auto restore = useDoubleClickInterval(400);
        const QPointF at(100, 100);
        FilterRig rig;
        QVERIFY(rig.armAt(at, 1000));
        QVERIFY(rig.send(QEvent::MouseMove, at, 1006));

        QVERIFY(!rig.press(at, 1010));
        QVERIFY(!rig.send(QEvent::MouseButtonDblClick, at, 1010, Qt::LeftButton, Qt::LeftButton));
        QVERIFY(!rig.send(QEvent::MouseMove, at, 1012, Qt::NoButton, Qt::LeftButton));
        QVERIFY(rig.send(QEvent::MouseButtonRelease, at, 1013, Qt::RightButton, Qt::LeftButton));
        QVERIFY(!rig.release(at, 1015));

        QVERIFY(rig.send(QEvent::MouseMove, at, 1016));
        QVERIFY(rig.send(QEvent::MouseButtonDblClick, at, 1017, Qt::LeftButton, Qt::LeftButton));
    }

    // The filter reports a right press only while the popup is open, and the press still reaches what's under it (#570).
    void reportsARightPressWhileOpen()
    {
        FilterRig rig;
        QSignalSpy pressed(&rig.filter, &SecondClickFilter::rightPressed);
        rig.filter.setOpen(true);
        QVERIFY(rig.send(QEvent::MouseButtonPress, {30, 40}, 1000, Qt::RightButton, Qt::RightButton));
        QCOMPARE(pressed.size(), 1);
        QCOMPARE(pressed[0][0].toPointF(), QPointF(30, 40));
        rig.filter.setOpen(false);
        QVERIFY(rig.send(QEvent::MouseButtonPress, {30, 40}, 2000, Qt::RightButton, Qt::RightButton));
        QCOMPARE(pressed.size(), 1);
    }

    // #493: with `within` set, only a press inside `within` counts while the popup is open. A press
    // outside `within` is the last press before the popup closes, so the guard passes the next
    // press.
    void secondClickFilterCountsOnlyPressesWithin_data()
    {
        QTest::addColumn<QPointF>("at");
        QTest::addColumn<bool>("swallowed");
        QTest::newRow("inside") << QPointF(100, 100) << true;
        QTest::newRow("outside") << QPointF(300, 100) << false;
    }

    void secondClickFilterCountsOnlyPressesWithin()
    {
        QFETCH(QPointF, at);
        QFETCH(bool, swallowed);
        const auto restore = useDoubleClickInterval(400);
        FilterRig rig;
        QQuickItem popupItem(rig.window.contentItem());
        popupItem.setSize({200, 200});
        rig.filter.setWithin(&popupItem);
        rig.filter.setOpen(true);
        QVERIFY(rig.press(QPointF(100, 100), 900));   // inside, then the press under test
        QVERIFY(rig.release(QPointF(100, 100), 905));
        QVERIFY(rig.press(at, 1000));
        QVERIFY(rig.release(at, 1005));
        rig.filter.setOpen(false);

        QCOMPARE(!rig.press(at, 1010), swallowed);
    }

    // #493: a submenu loses its overlay as it closes, so the guard's item becomes null at the moment
    // the guard arms. The guard still filters the window's events and swallows the second click.
    void secondClickFilterKeepsItsWindowWhenItsItemGoes()
    {
        const auto restore = useDoubleClickInterval(400);
        const QPointF at(100, 100);
        FilterRig rig;
        QVERIFY(rig.armAt(at, 1000));
        rig.filter.setItem(nullptr);

        QVERIFY(!rig.press(at, 1010));
    }

    // The window can miss the release of a swallowed press, for example when the operator switches
    // apps with the button held. The next move with no button pressed ends the swallow, so hover
    // effects and tooltips still work.
    void secondClickFilterStopsSwallowingAtAMoveWithoutTheButton()
    {
        const auto restore = useDoubleClickInterval(400);
        const QPointF at(100, 100);
        FilterRig rig;
        QVERIFY(rig.armAt(at, 1000));
        QVERIFY(!rig.press(at, 1010));

        QVERIFY(rig.send(QEvent::MouseMove, at + QPointF(50, 0), 2000));
        QVERIFY(rig.send(QEvent::MouseMove, at + QPointF(60, 0), 2010));
    }

    // A popup that closes on Esc or from code, with no press since it opened, blocks nothing. This
    // holds even right after a close that armed the guard, for example when a dialog reopens at once.
    void secondClickFilterBlocksNothingAfterACloseWithNoPress()
    {
        const auto restore = useDoubleClickInterval(400);
        const QPointF at(100, 100);
        FilterRig rig;
        QVERIFY(rig.armAt(at, 1000));
        QVERIFY(rig.armAt(at, 1010));   // a popup reopened at once takes a second click
        rig.filter.setOpen(true);
        rig.filter.setOpen(false);

        QVERIFY(rig.press(at, 1020));
    }
};

QTEST_MAIN(SecondClickFilterTest)
#include "tst_secondclickfilter.moc"

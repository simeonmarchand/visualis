#include "live/slidetimer.h"
#include "output/testpattern.h"

#include <QQmlProperty>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "operatorharness.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the slide timer's controls in the operator window (#377): the item menu's dialog, the right rail's
// strip and the mark on the item's header. tst_slidetimer tests what the timer does, and tst_serviceedits
// tests how an item stores it.
class SlideTimerUiTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void theItemMenuSetsASlideTimer()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QObject *menu = window->findChild<QObject *>("itemMenu");
        QObject *entry = window->findChild<QObject *>("itemSlideTimer");
        QObject *dialog = window->findChild<QObject *>("slideTimerDialog");
        QVERIFY(menu && entry && dialog);
        const auto open = [&](int row) {
            rightClick(window, item(window, QStringLiteral("serviceItem%1").arg(row)));
            return QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
        };
        const auto choose = [&] {
            return QMetaObject::invokeMethod(entry, "triggered") && QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); })
                   && QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); });
        };
        const auto timer = [&] {
            const QVariantMap row = m_services->items()[1].toMap();
            return QStringLiteral("%1 %2").arg(row["advanceSeconds"].toInt()).arg(row["advanceThen"].toString());
        };

        QVERIFY(open(1));
        QVERIFY(choose());
        QCOMPARE(item(window, "slideTimerSeconds")->property("value").toInt(), 10);
        QVERIFY(!item(window, "slideTimerReset")->isEnabled());
        click(window, "slideTimerStartOver");
        click(window, "slideTimerSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(timer(), QStringLiteral("10 startOver"));

        // The dialog also saves when only the choice changed.
        QVERIFY(open(1));
        QVERIFY(choose());
        QCOMPARE(item(window, "slideTimerThen")->property("currentIndex").toInt(), 1);
        snapshot(window, "slide-timer-dialog");
        click(window, "slideTimerNextItem");
        click(window, "slideTimerSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(timer(), QStringLiteral("10 nextItem"));

        QVERIFY(open(1));
        QVERIFY(choose());
        click(window, "slideTimerReset");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(timer(), QStringLiteral("0 stay"));

        QVERIFY(open(2));   // the header
        QVERIFY(!entry->property("enabled").toBool());
    }

    // The strip appears when a slide goes live, and the Clear buttons stay where they are.
    void theRailShowsTheSlideTimerAndPausesIt()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(setTimer(0, 600, "stay"));
        QQuickItem *strip = item(window, "slideTimerRow");
        const QRectF clearAll = sceneRect(item(window, "clearAllButton"));
        QVERIFY(!strip->isVisible());
        QVERIFY(m_services->goLive(1));   // it has no timer
        QVERIFY(!strip->isVisible());
        QVERIFY(m_services->goLive(0));
        QTRY_VERIFY(strip->isVisible());
        QQuickItem *text = item(window, "slideTimerText");
        QTRY_VERIFY(text->property("text").toString().startsWith("Next slide in "));
        QCOMPARE(sceneRect(item(window, "clearAllButton")), clearAll);
        snapshot(window, "rail-slides-counting-300");

        click(window, "slideTimerPause");
        QTRY_COMPARE(text->property("text").toString(), QStringLiteral("Paused"));
        snapshot(window, "rail-slides-paused-300");
        click(window, "slideTimerPause");
        QTRY_VERIFY(text->property("text").toString().startsWith("Next slide in "));
        click(window, "blackButton");
        QTRY_COMPARE(text->property("text").toString(), QStringLiteral("Waiting"));
        snapshot(window, "rail-slides-waiting-300");
    }

    // The app's test pattern reaches the timer.
    void aTestPatternMakesItWait()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(setTimer(0, 600, "stay"));
        QVERIFY(m_services->goLive(0));
        auto *timer = m_engine->singletonInstance<SlideTimer *>("Visualis.Ui", "SlideTimer");
        auto *pattern = m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
        QVERIFY(timer && pattern && window);
        pattern->choose(TestPattern::ColorBars, QString());
        QCOMPARE(timer->text(), QStringLiteral("Waiting"));
        pattern->stop();
        QVERIFY(timer->text().startsWith("Next slide in "));
    }

    void theStripFitsTheNarrowestRail()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(setTimer(0, 3600, "startOver"));
        QVERIFY(m_services->goLive(0, 2));   // the longest text, "Starts over in 1:00:00"
        QQuickItem *rail = item(window, "rightRail");
        QVERIFY(QQmlProperty(rail, "SplitView.preferredWidth", qmlContext(rail)).write(1));
        QTRY_COMPARE(rail->width(), 250);
        QQuickItem *strip = item(window, "slideTimerRow");
        QQuickItem *text = item(window, "slideTimerText");
        QTRY_VERIFY(strip->isVisible());
        QVERIFY(text->property("text").toString().startsWith("Starts over in "));
        window->grabWindow();
        QVERIFY(sceneRect(strip).contains(sceneRect(text)));
        QVERIFY(text->width() >= text->implicitWidth());
        QVERIFY(!item(window, "slideTimerName")->property("truncated").toBool());
        snapshot(window, "rail-slides-counting-250");
        click(window, "slideTimerPause");
        QTRY_COMPARE(text->property("text").toString(), QStringLiteral("Paused"));
        snapshot(window, "rail-slides-paused-250");
        click(window, "slideTimerPause");
        click(window, "clearTextButton");
        QTRY_COMPARE(text->property("text").toString(), QStringLiteral("Waiting"));
        snapshot(window, "rail-slides-waiting-250");
    }

    void theHeaderMarksAnItemWithASlideTimer()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *mark = item(window, "gridHeaderSlideTimer0");
        QVERIFY(!mark->isVisible());
        QVERIFY(setTimer(0, 10, "startOver"));
        QTRY_VERIFY(item(window, "gridHeaderSlideTimer0")->isVisible());
        mark = item(window, "gridHeaderSlideTimer0");
        QCOMPARE(mark->property("description").toString(),
                 QStringLiteral("Each slide stays for 10 seconds, then it starts over"));
        QVERIFY(!item(window, "gridHeaderSlideTimer1")->isVisible());
        window->grabWindow();   // lays out the header, so the mark is in its place
        QTest::mouseMove(window, sceneRect(mark).center().toPoint());
        QObject *tip = mark->findChild<QObject *>("slideTimerTooltip");
        QVERIFY(tip);
        QTRY_VERIFY(tip->property("opened").toBool());
        QCOMPARE(tip->property("text"), mark->property("description"));
        snapshot(window, "header-mark-wide");

        QTest::mouseMove(window, QPoint(1, 1));
        window->resize(window->minimumSize());
        QTRY_VERIFY(item(window, "serviceBar")->property("stacked").toBool());
        QTRY_VERIFY(sceneRect(item(window, "gridHeaderFill0")).contains(sceneRect(item(window, "gridEdit0"))));
        QVERIFY(sceneRect(item(window, "gridHeaderFill0")).contains(sceneRect(mark)));
        QTRY_VERIFY(item(window, "gridHeaderTitle0")->width() >= 60);
        snapshot(window, "header-mark-narrow");
    }

private:
    static QRectF sceneRect(QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); }
    bool setTimer(int index, int seconds, const QString &then)
    {
        return m_services->setItemAdvance(m_services->openId(), itemField(index, "id"), seconds, then);
    }
};

QTEST_MAIN(SlideTimerUiTest)
#include "tst_slidetimerui.moc"

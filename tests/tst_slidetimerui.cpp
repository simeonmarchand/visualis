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

    // An automatic step never moves the operator's place in Show. The operator's own Next still brings the
    // live slide into view (#184).
    void anAutomaticStepLeavesShowWhereTheOperatorScrolled_data() { views(); }
    void anAutomaticStepLeavesShowWhereTheOperatorScrolled()
    {
        QFETCH(QString, view);
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        click(window, view);
        QVERIFY(m_services->goLive(0, 4));
        QTRY_VERIFY(liveInView(grid));
        m_services->pick(7);
        QTRY_VERIFY(!liveInView(grid));
        const QString picked = grid->property("pickedItemId").toString();
        QVERIFY(!picked.isEmpty());
        window->grabWindow();
        const qreal place = grid->property("contentY").toReal();

        QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));   // the next slide
        QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));   // the next item
        QCOMPARE(m_live->itemIndex(), 1);
        window->grabWindow();
        QCOMPARE(grid->property("contentY").toReal(), place);
        QCOMPARE(grid->property("pickedItemId").toString(), picked);
        QCOMPARE(m_services->selectedIndex(), 7);

        QVERIFY(m_live->next());
        QTRY_VERIFY(liveInView(grid));
        QCOMPARE(grid->property("pickedItemId").toString(), QString());
    }

    void anAutomaticStepFollowsTheLiveSlideInView_data() { views(); }
    void anAutomaticStepFollowsTheLiveSlideInView()
    {
        QFETCH(QString, view);
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        click(window, view);
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(liveInView(grid));
        const qreal start = grid->property("contentY").toReal();
        for (int step = 0; step < 20; ++step) {
            QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
            QTRY_VERIFY2(liveInView(grid), qPrintable(QString::number(step)));
        }
        QCOMPARE(m_live->itemIndex(), 3);
        QVERIFY(grid->property("contentY").toReal() > start);
        QCOMPARE(m_services->selectedIndex(), 3);

        // A collapsed item shows only its header, and that counts as its slide.
        m_services->setCollapsed(itemField(4, "id"), true);
        QTRY_VERIFY(m_live->goToSlide(m_live->slideCount() - 1) && liveInView(grid));
        QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
        QCOMPARE(m_live->itemIndex(), 4);
        QTRY_VERIFY(liveInView(grid));
        for (int step = 0; step < 6; ++step)
            QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
        QCOMPARE(m_live->itemIndex(), 5);
        QTRY_VERIFY(liveInView(grid));
    }

    // Once the operator scrolls, automatic steps leave Show there, even with the live slide still in view.
    // A slide the operator takes live ends that.
    void onceScrolledShowStaysUntilTheOperatorTakesASlideLive_data()
    {
        QTest::addColumn<QString>("way");
        for (const char *way : {"wheel", "scroll bar", "pick"})
            QTest::newRow(way) << QString::fromLatin1(way);
    }
    void onceScrolledShowStaysUntilTheOperatorTakesASlideLive()
    {
        QFETCH(QString, way);
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        click(window, "serviceViewText");
        QVERIFY(m_services->goLive(0, 5));
        QTRY_VERIFY(liveInView(grid));
        window->grabWindow();
        const auto place = [grid] { return grid->property("contentY").toReal(); };
        const qreal start = place();
        if (way == "wheel") {
            const QPointF at = grid->mapToScene(QPointF(grid->width() / 2, grid->height() / 2));
            QWheelEvent wheel(at, window->mapToGlobal(at), {}, QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false);
            QGuiApplication::sendEvent(window, &wheel);
        } else if (way == "scroll bar") {
            auto *bar = qvariant_cast<QQuickItem *>(QQmlProperty::read(grid, "ScrollBar.vertical", qmlContext(grid)));
            QVERIFY(bar);
            const QPoint top = bar->mapToScene(QPointF(bar->width() / 2, 8)).toPoint();
            QTest::mousePress(window, Qt::LeftButton, {}, top);
            QTest::mouseMove(window, top + QPoint(0, 4));
            QTest::mouseMove(window, top + QPoint(0, 8));
            QTest::mouseRelease(window, Qt::LeftButton, {}, top + QPoint(0, 8));
        } else {
            m_services->pick(1);
        }
        QTRY_VERIFY(place() > start && !grid->property("moving").toBool());
        window->grabWindow();
        if (way != "pick")
            QVERIFY(liveInView(grid));
        const qreal scrolled = place();
        QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::StartOver));
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::StartOver));   // the next slide
        window->grabWindow();
        QCOMPARE(place(), scrolled);

        QVERIFY(m_live->previous());
        QTRY_VERIFY(liveInView(grid));
        const qreal back = place();
        QVERIFY(back < scrolled);
        for (int step = 0; step < 16; ++step)
            QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
        QTRY_VERIFY(liveInView(grid));
        QVERIFY(place() > back);
    }

    // The Arrangements bar is inside Show's list. If its row left the view, the typing would be lost and the
    // rest of it would run live keys.
    void anAutomaticStepLeavesAnArrangementsNameAlone()
    {
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(liveInView(grid));
        click(window, "gridArrangements0");
        QQuickItem *bar = item(window, "serviceArrangementBar0");
        QTRY_VERIFY(findItem(bar, "newArrangementButton")->isVisible());
        window->grabWindow();
        click(window, findItem(bar, "newArrangementButton"));
        QQuickItem *name = findItem(bar, "arrangementNameInput");
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_A);
        const qreal place = grid->property("contentY").toReal();
        for (int step = 0; step < 14; ++step)
            QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
        QCOMPARE(m_live->itemIndex(), 2);
        window->grabWindow();
        QCOMPARE(grid->property("contentY").toReal(), place);
        QVERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_C);   // still typing, not Clear Text
        QCOMPARE(name->property("text").toString(), QStringLiteral("ac"));
        QVERIFY(!m_live->textCleared());
    }

    void anAutomaticStepLeavesAChipDragAlone()
    {
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(liveInView(grid));
        click(window, "gridArrangements0");
        QQuickItem *bar = item(window, "serviceArrangementBar0");
        QTRY_VERIFY(findItem(bar, "masterGroupChip_0"));
        window->grabWindow();
        const QPoint chip = centreOf(*findItem(bar, "masterGroupChip_0"));
        QTest::mousePress(window, Qt::LeftButton, {}, chip);
        for (int i = 1; i <= 6; ++i)
            QTest::mouseMove(window, chip + QPoint(i * 5, i));
        const bool dragged = bar->property("dragging").toBool();
        const qreal place = grid->property("contentY").toReal();
        for (int step = 0; step < 14; ++step)
            m_live->takeAutoStep(SlideAdvance::Then::NextItem);
        window->grabWindow();
        const qreal after = grid->property("contentY").toReal();
        const bool stillDragged = bar->property("dragging").toBool();
        QTest::mouseMove(window, chip);
        QTest::mouseRelease(window, Qt::LeftButton, {}, chip);
        QVERIFY(dragged);
        QCOMPARE(m_live->itemIndex(), 2);
        QCOMPARE(after, place);
        QVERIFY(stillDragged);
    }

    // Nothing moves under an open menu, and a step onto the next item doesn't close the item's menu.
    void anAutomaticStepLeavesAnOpenMenuAlone()
    {
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 5));
        QTRY_VERIFY(liveInView(grid));
        QObject *menu = window->findChild<QObject *>("itemMenu");
        QVERIFY(menu);
        rightClick(window, item(window, "serviceItem0"));
        QTRY_VERIFY(menu->property("opened").toBool());
        const QString menuItem = menu->property("itemId").toString();
        window->grabWindow();
        const qreal place = grid->property("contentY").toReal();
        for (int step = 0; step < 6; ++step)
            QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
        QCOMPARE(m_live->itemIndex(), 1);
        window->grabWindow();
        QCOMPARE(grid->property("contentY").toReal(), place);
        QVERIFY(menu->property("opened").toBool());
        QCOMPARE(menu->property("itemId").toString(), menuItem);

        // Later changes to the service leave it open too. The operator's own selection closes it.
        QVERIFY(setTimer(5, 10, "stay"));
        QVERIFY(menu->property("opened").toBool());
        QCOMPARE(menu->property("itemId").toString(), menuItem);
        m_services->select(4);
        QTRY_VERIFY(!menu->property("visible").toBool());
    }

    // The tile under a dragged file stays there, so the file lands on the slide it was over.
    void anAutomaticStepLeavesADragAlone()
    {
        importImage("Sunrise");
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 5));
        QTRY_VERIFY(liveInView(grid));
        click(window, item(window, "mediaTab"));
        window->grabWindow();
        const QPoint from = centreOf(*item(window, "mediaTile0")), to = centreOf(*item(window, "serviceTile0_4"));
        const qreal place = grid->property("contentY").toReal();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTRY_VERIFY(item(window, "serviceTile0_4")->property("dropHighlighted").toBool());
        for (int step = 0; step < 6; ++step)
            QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
        QCOMPARE(m_live->itemIndex(), 1);
        window->grabWindow();
        QCOMPARE(grid->property("contentY").toReal(), place);
        QVERIFY(item(window, "serviceTile0_4")->property("dropHighlighted").toBool());
        QTest::mouseMove(window, from);   // drops it nowhere
        QTest::mouseRelease(window, Qt::LeftButton, {}, from);
    }

    // A step can rebuild the service's items, for example when it leaves a reading that was kept through a
    // change of Bibles. The sidebar's list stays where it is, as after any edit. Another service starts at
    // the top.
    void theSidebarKeepsItsPlaceWhenTheItemsAreRebuilt()
    {
        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        for (int i = 0; i < 30; ++i)
            QVERIFY(m_services->addText(evening, QStringLiteral("Item %1").arg(i), "Text"));
        QQuickWindow *window = longServiceWindow();
        const QString song = itemField(0, "songId");
        for (int i = 0; i < 20; ++i)
            QVERIFY(m_services->addSong(song));
        QQuickItem *list = item(window, "serviceItems");
        window->grabWindow();
        QVERIFY(list->setProperty("contentY", 200));
        const auto place = [&] {
            window->grabWindow();
            return list->property("contentY").toReal() - list->property("originY").toReal();
        };
        QCOMPARE(place(), 200);
        QVERIFY(setTimer(0, 10, "stay"));
        QCOMPARE(place(), 200);
        QVERIFY(m_services->openService(evening));
        QCOMPARE(place(), 0);
    }

    // The operator's flick goes on where it was going.
    void anAutomaticStepLeavesAFlickAlone()
    {
        QQuickWindow *window = longServiceWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(liveInView(grid));
        QVERIFY(QMetaObject::invokeMethod(grid, "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -3000)));
        QVERIFY(grid->property("moving").toBool());
        QVERIFY(m_live->takeAutoStep(SlideAdvance::Then::NextItem));
        QVERIFY(grid->property("moving").toBool());
        QTRY_VERIFY(!grid->property("moving").toBool());
        QVERIFY(!liveInView(grid));
    }

    void theDialogsChoicesHaveNames()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QObject *dialog = window->findChild<QObject *>("slideTimerDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QString, m_services->openId()),
                                          Q_ARG(QVariant, m_services->items()[0])));
        QTRY_VERIFY(dialog->property("opened").toBool());
        const auto name = [&](const char *button) {
            QQuickItem *choice = item(window, button);
            return QQmlProperty::read(choice, "Accessible.name", qmlContext(choice)).toString();
        };
        QCOMPARE(name("slideTimerStay"), QStringLiteral("Stay"));
        QCOMPARE(name("slideTimerStartOver"), QStringLiteral("Start over"));
        QCOMPARE(name("slideTimerNextItem"), QStringLiteral("Next item"));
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
    // Show's three views.
    static void views()
    {
        QTest::addColumn<QString>("view");
        for (const char *view : {"serviceViewGrid", "serviceViewList", "serviceViewText"})
            QTest::newRow(view) << QString::fromLatin1(view);
    }
    // 12 songs with 6 slides each, more than the window shows.
    QQuickWindow *longServiceWindow()
    {
        QString lyrics = QStringLiteral("Verse 1\n");
        for (int i = 1; i <= 6; ++i)
            lyrics += QStringLiteral("Line %1\n\n").arg(i);
        if (!m_services->createService("Long"))
            qFatal("couldn't create the test service");
        for (int i = 1; i <= 12; ++i) {
            if (!m_songs->createFromPaste(QStringLiteral("Song %1").arg(i), lyrics) || !m_services->addSong(m_songs->selectedId()))
                qFatal("couldn't add a test song");
        }
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        click(window, "serviceViewGrid");   // the view is remembered from the last test
        return window;
    }
    // Whether the row that shows the live slide is wholly inside the grid.
    bool liveInView(QQuickItem *grid) const
    {
        int row = -1;
        QMetaObject::invokeMethod(grid->property("model").value<QObject *>(), "rowOf", Q_RETURN_ARG(int, row),
                                  Q_ARG(int, m_live->itemIndex()), Q_ARG(int, m_live->slideIndex()));
        QQuickItem *shown = row >= 0 ? placedItem(grid, row) : nullptr;
        if (!shown)
            return false;
        const qreal top = shown->mapToItem(grid, QPointF()).y();
        return top > -1 && top + shown->height() < grid->height() + 1;
    }
    bool setTimer(int index, int seconds, const QString &then)
    {
        return m_services->setItemAdvance(m_services->openId(), itemField(index, "id"), seconds, then);
    }
};

QTEST_MAIN(SlideTimerUiTest)
#include "tst_slidetimerui.moc"

#include "live/slidetimer.h"
#include "output/testpattern.h"
#include "ui/servicegridsettings.h"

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
        QObject *entry = menuEntry(window, "itemMenu", "itemSlideTimer");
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

        // A header has its own menu, without a slide timer (#570).
        rightClick(window, item(window, "serviceItem2"));
        QTRY_VERIFY(window->findChild<QObject *>("headerMenu")->property("opened").toBool());
        QVERIFY(!menu->property("visible").toBool());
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

    // The operator gives one slide its own time from the slide's menu in Show (#602). tst_serviceslides tests
    // how the time is stored.
    void theSlideMenuSetsOneSlidesTime_data()
    {
        QTest::addColumn<int>("itemIndex");
        QTest::newRow("a deck's slide") << 0;
        QTest::newRow("a song's slide") << 1;
    }

    void theSlideMenuSetsOneSlidesTime()
    {
        QFETCH(int, itemIndex);
        deckSongAndText();
        QQuickWindow *window = activeOperatorWindow();
        QObject *menu = slideMenu(window, itemIndex);
        QObject *dialog = window->findChild<QObject *>("slideTimeDialog");
        QVERIFY(menu && dialog);
        const auto ownTime = [&](int slide) {
            QQuickItem *badge = findItem(serviceTile(window, itemIndex, slide), "ownTimeBadge");
            return badge->isVisible() ? badge->property("text").toString() : QString();
        };
        const QString name = itemField(itemIndex, "songId").isEmpty() ? "itemSlideTime" : "showSlideMenuTime";
        const auto entry = [&] { return popupItem(menu, name); };

        // The item has no timer yet, and the menu says what to do.
        QVERIFY(openSlideMenu(window, itemIndex, 1));
        QVERIFY(entry()->isVisible());
        QVERIFY(!entry()->isEnabled());
        QVERIFY(entry()->property("toolTip").toString().contains("Slide timer"));
        QVERIFY(closeMenu(menu));

        QVERIFY(setTimer(itemIndex, 10, "startOver"));
        QVERIFY(openSlideMenu(window, itemIndex, 1));
        QVERIFY(entry()->isEnabled());
        snapshot(window, QStringLiteral("slide-menu-%1").arg(itemIndex));
        click(window, entry());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "slideTimeSeconds")->property("value").toInt(), 10);   // the item's
        QCOMPARE(item(window, "slideTimeSubject")->property("text").toString(),
                 QStringLiteral("Slide 2 of ") + itemField(itemIndex, "title"));
        QVERIFY(!item(window, "slideTimeReset")->isEnabled());
        click(window, "slideTimeSave");   // changes nothing, so the slide still follows the item
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(ownTime(1), QString());

        QVERIFY(openSlideMenu(window, itemIndex, 1));
        click(window, entry());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(dialog->setProperty("seconds", 20));
        snapshot(window, QStringLiteral("slide-time-dialog-%1").arg(itemIndex));
        click(window, "slideTimeSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(ownTime(1), QStringLiteral("0:20"));
        QCOMPARE(ownTime(0), QString());
        QCOMPARE(ownTime(2), QString());

        QVERIFY(openSlideMenu(window, itemIndex, 1));
        click(window, entry());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "slideTimeSeconds")->property("value").toInt(), 20);
        click(window, "slideTimeReset");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(ownTime(1), QString());
    }

    // A repeated section's slides share one time, but the dialog names the slide that was clicked.
    void aRepeatedSectionsSlideIsNamedByItsOwnPlace()
    {
        const QString sunday = deckSongAndText();
        std::optional<Song> song = m_songs->loadSong(QUuid::fromString(itemField(1, "songId")));
        QVERIFY(song && song->groups.size() == 2);
        const QUuid verse = song->groups[0].id, chorus = song->groups[1].id;
        const Arrangement twice{QUuid::createUuid(), QStringLiteral("Twice"), {chorus, verse, chorus}, {}};
        song->arrangements << twice;
        QVERIFY(m_songs->saveSong(*song).ok);
        QVERIFY(m_services->setItemArrangement(sunday, itemField(1, "id"), twice.id.toString(QUuid::WithoutBraces)));
        QVERIFY(setTimer(1, 10, "stay"));
        QQuickWindow *window = activeOperatorWindow();
        click(window, "serviceViewGrid");
        QObject *dialog = window->findChild<QObject *>("slideTimeDialog");
        QVERIFY(openSlideMenu(window, 1, 3));
        click(window, popupItem(window->findChild<QObject *>("showSlideMenu"), "showSlideMenuTime"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "slideTimeSubject")->property("text").toString(), QStringLiteral("Slide 4 of Song 1"));
        QVERIFY(dialog->setProperty("seconds", 20));
        click(window, "slideTimeSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QStringList times;
        for (const QVariant &slide : m_services->slidesFor(1))
            times << slide.toMap()["ownTime"].toString();
        QCOMPARE(times, (QStringList{"0:20", "", "", "0:20"}));
    }

    void aLibrarySongsSlideHasNoTimeOnScreen()
    {
        makeSongs({"Song 1"});
        m_services->showLibrarySong();
        QQuickWindow *window = activeOperatorWindow();
        QObject *menu = window->findChild<QObject *>("showSlideMenu");
        QQuickItem *tile = nullptr;
        QTRY_VERIFY((tile = findItem(window->contentItem(), QStringLiteral("slideTile0"))) != nullptr);
        rightClick(window, tile);
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(!popupItem(menu, "showSlideMenuTime")->isVisible());
        QVERIFY(popupItem(menu, "showSlideMenuTransitions")->isVisible());
    }

    // The menu acts on the item that was right-clicked, so every selected slide must be in that item.
    void selectedSlidesOfOneItemGetOneTime()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, "serviceViewGrid");
        QVERIFY(setTimer(0, 10, "stay"));
        QObject *menu = window->findChild<QObject *>("showSlideMenu");
        QObject *dialog = window->findChild<QObject *>("slideTimeDialog");
        const auto select = [&](int itemIndex, int slide) {
            QQuickItem *tile = serviceTile(window, itemIndex, slide);
            QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, sceneRect(tile).center().toPoint());
            return QTest::qWaitFor([&] { return serviceTile(window, itemIndex, slide)->property("inSelection").toBool(); });
        };
        QVERIFY(select(0, 0) && select(0, 2));
        QVERIFY(openSlideMenu(window, 0, 2));
        click(window, popupItem(menu, "showSlideMenuTime"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "slideTimeSubject")->property("text").toString(), QStringLiteral("2 slides of Song 1"));
        QVERIFY(dialog->setProperty("seconds", 20));
        click(window, "slideTimeSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        const auto own = [&](int slide) { return m_services->slidesFor(0)[slide].toMap()["ownSeconds"].toInt(); };
        QCOMPARE(own(0), 20);
        QCOMPARE(own(1), 0);
        QCOMPARE(own(2), 20);

        // If the slides' times differ, the dialog starts from the item's time, and Save gives it to all of them.
        QVERIFY(select(0, 1));
        QVERIFY(openSlideMenu(window, 0, 2));
        click(window, popupItem(menu, "showSlideMenuTime"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "slideTimeSeconds")->property("value").toInt(), 10);
        QVERIFY(item(window, "slideTimeReset")->isEnabled());
        click(window, "slideTimeSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        for (int slide = 0; slide < 3; ++slide)
            QCOMPARE(own(slide), 10);

        QVERIFY(select(1, 0));
        QVERIFY(openSlideMenu(window, 0, 2));
        QQuickItem *entry = popupItem(menu, "showSlideMenuTime");
        QVERIFY(entry->isVisible() && !entry->isEnabled());
        QVERIFY(entry->property("toolTip").toString().contains("aren't all in this item"));
    }

    // The mark is inside the tile and covers no other mark, even on the smallest tile with the longest
    // time.
    void theTilesMarkFits_data()
    {
        QTest::addColumn<int>("tileWidth");
        QTest::newRow("smallest") << ServiceGridSettings::minTileWidth();
        QTest::newRow("default") << ServiceGridSettings::defaultTileWidth();
    }

    void theTilesMarkFits()
    {
        QFETCH(int, tileWidth);
        const QString sunday = deckSongAndText();
        QVERIFY(m_services->addMedia(sunday, importStill("Welcome.png"), "Welcome picture", -1));
        QVERIFY(m_services->addText(sunday, "Long", QStringList(200, "far too many words for one slide").join(' ')));
        QQuickWindow *window = activeOperatorWindow();
        click(window, "serviceViewGrid");
        m_engine->singletonInstance<ServiceGridSettings *>("Visualis.Ui", "ServiceGridSettings")->setTileWidth(tileWidth);
        const auto setOwn = [&](int itemIndex, int slide, int seconds) {
            const QString key = m_services->slidesFor(itemIndex)[slide].toMap()["itemSlideKey"].toString();
            return setTimer(itemIndex, 10, "startOver")
                   && m_services->setSlideTime(sunday, itemField(itemIndex, "id"), {key}, seconds);
        };
        QVERIFY(setOwn(0, 1, 20) && setOwn(1, 0, 3600) && setOwn(3, 0, 3600) && setOwn(4, 0, 3600));
        QVERIFY(m_services->goLive(1, 0));
        for (const auto &[itemIndex, slide] : {std::pair(0, 1), std::pair(1, 0), std::pair(3, 0), std::pair(4, 0)}) {
            QQuickItem *tile = serviceTile(window, itemIndex, slide);
            QQuickItem *badge = findItem(tile, "ownTimeBadge");
            QTRY_VERIFY(badge->isVisible());
            tile->setProperty("width", tileWidth);   // the grid stretches its tiles to fill the row
            if (itemIndex == 3) {   // as if it were a long video, with the widest badge
                const QString id = m_services->slidesFor(3)[0].toMap()["background"].toMap()["id"].toString();
                QVERIFY(m_live->setBackground(*parseBackground(id), {}));
                tile->setProperty("background", QVariantMap{{"id", id}, {"kind", "video"}, {"duration", "1:02:03"}});
                QTRY_VERIFY(findItem(tile, "mediaBadge")->property("text").toString().startsWith("Playing"));
                QVERIFY(findItem(tile, "mediaBadge")->isVisible());
            }
            if (itemIndex == 4)
                QTRY_VERIFY(findItem(tile, "cutTextBadge")->property("active").toBool());
            window->grabWindow();   // lays the tile out
            const QRectF mark = sceneRect(badge);
            QVERIFY(sceneRect(tile).contains(mark));
            QVERIFY(mark.width() >= badge->implicitWidth());   // its text isn't cut
            for (const char *other : {"groupName", "slideLabelChip", "liveBadge", "mediaBadge", "cutTextBadge", "backgroundTrouble"}) {
                QQuickItem *item = findItem(tile, other);
                QVERIFY2(!item || !item->isVisible() || item->width() == 0 || !sceneRect(item).intersects(mark), other);
            }
        }
        snapshot(window, QStringLiteral("tiles-media-%1").arg(tileWidth));
        serviceTile(window, 0, 1);   // scrolls back up
        snapshot(window, QStringLiteral("tiles-%1").arg(tileWidth));
    }

    // The text view has no tile, so its row shows the mark.
    void theTextViewsRowShowsASlidesOwnTime()
    {
        const QString sunday = deckSongAndText();
        QQuickWindow *window = activeOperatorWindow();
        click(window, "serviceViewText");
        QVERIFY(setTimer(1, 10, "stay"));
        const QString key = m_services->slidesFor(1)[0].toMap()["itemSlideKey"].toString();
        QVERIFY(m_services->setSlideTime(sunday, itemField(1, "id"), {key}, 20));
        const auto badge = [&](int slide) {
            return findItem(serviceTile(window, 1, slide, QStringLiteral("serviceTextRow")), "ownTimeBadge");
        };
        QTRY_VERIFY(badge(0)->isVisible());
        QCOMPARE(badge(0)->property("text").toString(), QStringLiteral("0:20"));
        QVERIFY(!badge(1)->isVisible());
        snapshot(window, "text-view");
        click(window, "serviceViewGrid");
    }

private:
    // The menu that the slides of item `itemIndex` open. A slide that isn't a song slide has its item's menu (#570).
    QObject *slideMenu(QQuickWindow *window, int itemIndex) const
    {
        return window->findChild<QObject *>(itemField(itemIndex, "songId").isEmpty() ? "slideItemMenu" : "showSlideMenu");
    }
    bool openSlideMenu(QQuickWindow *window, int itemIndex, int slide)
    {
        QObject *menu = slideMenu(window, itemIndex);
        rightClick(window, serviceTile(window, itemIndex, slide));
        return QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
    }
    static bool closeMenu(QObject *menu)
    {
        return QMetaObject::invokeMethod(menu, "close")
               && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
    }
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

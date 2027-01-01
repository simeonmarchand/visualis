#include "contrast.h"
#include "fakecloud.h"
#include "operatorharness.h"
#include "testbuild.h"
#include "input/inputmappings.h"
#include "library/showselection.h"
#include "library/songeditor.h"
#include "media/mediaresolve.h"
#include "live/slidelabels.h"
#include "song/slidelist.h"
#include "template/overrides.h"
#include "ui/servicegridsettings.h"

#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Show mode's whole service (#156): every item's slides under its header, run by clicks and
// keys, following what's live.
class ShowViewTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QSettings().remove("show");   // each test starts in the grid at the usual size
        QVERIFY(initHarness());
    }
    void cleanup() { m_engine.reset(); }

    // A tile in another item takes that item live at that slide; one in the live item moves
    // within it.
    void clickingATileGoesLive()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 2));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 2);
        click(window, serviceTile(window, 1, 0));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        click(window, serviceTile(window, 4, 1));   // past the Offering header
        QCOMPARE(m_live->itemIndex(), 4);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Another program moves Song 2 (live, at its last slide) ahead of Song 1. Reopened, LIVE
    // marks Song 2's row and NEXT Song 1's. The grid finds the live and next items by id (#176).
    // tst_servicelive's nextFollowsAnOutsideReorder tests where Next goes.
    void anOutsideReorderMovesTheMarksWithTheItems()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 2));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 2"));
        writeOutside("UPDATE service_item SET position = 1 - position WHERE id IN (?, ?)",
                     {itemField(0, "id"), itemField(1, "id")});
        reopen();
        QCOMPARE(itemField(0, "title"), QStringLiteral("Song 2"));

        QTRY_VERIFY(serviceTile(window, 0, 2)->property("isCurrent").toBool());
        QVERIFY(!serviceTile(window, 1, 2)->property("isCurrent").toBool());
        QVERIFY(item(window, "gridHeader0")->property("live").toBool());
        QVERIFY(!item(window, "gridHeader1")->property("live").toBool());
        QVERIFY(serviceTile(window, 1, 0)->property("isNext").toBool());
        QVERIFY(!serviceTile(window, 3, 0)->property("isNext").toBool());
    }

    // LIVE and NEXT mark the slides Next steps through, across items and past a header.
    void nextCrossesItemBoundaries()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(!serviceTile(window, 0, 0)->property("isNext").toBool());   // viewing alone doesn't arm Next
        click(window, serviceTile(window, 1, 2));   // Song 2's last slide
        QTRY_VERIFY(serviceTile(window, 1, 2)->property("isCurrent").toBool());
        QVERIFY(serviceTile(window, 3, 0)->property("isNext").toBool());   // Song 3, past Offering
        QVERIFY(!serviceTile(window, 1, 0)->property("isNext").toBool());

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->itemIndex(), 3);
        QCOMPARE(m_live->slideIndex(), 0);
        QTRY_VERIFY(serviceTile(window, 3, 0)->property("isCurrent").toBool());
        QVERIFY(serviceTile(window, 3, 1)->property("isNext").toBool());
        QVERIFY(!serviceTile(window, 1, 2)->property("isCurrent").toBool());

        // The arrows step slides too, though the click gave the list focus.
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Up);
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    void collapsingAHeaderHidesItsTiles()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(serviceTile(window, 1, 0)->isVisible());
        click(window, item(window, "gridCollapse1"));
        QTRY_COMPARE(shownTiles(window, 1), 0);
        QCOMPARE(m_services->collapsed(), QStringList{m_services->items()[1].toMap().value("id").toString()});
        QCOMPARE(shownTiles(window, 0), 3);

        click(window, item(window, "gridCollapse1"));
        QTRY_COMPARE(shownTiles(window, 1), 3);
    }

    // A click on an item in the sidebar puts its first slide at the top of the grid and marks it.
    // Nothing goes live (#512).
    void clickingAnItemInTheSidebarScrollsToItsFirstSlide()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(pickRow(window, 7));
        QTRY_VERIFY(firstSlideAtTop(grid, 7));
        QTRY_VERIFY(item(window, "serviceTile7_0")->property("isSelected").toBool());
        QVERIFY(!item(window, "serviceTile7_1")->property("isSelected").toBool());
        QVERIFY(!m_live->hasSlide());
    }

    // Selecting an item for any other reason than a sidebar click (an add, a relink, the live
    // service opening) only brings its header into view, and marks nothing (#512).
    void selectingAnItemScrollsToIt()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader11")));
        m_services->select(0);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader0")));

        // Selecting the selected item again, back from a library song, still brings it into view.
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader11")));
        QMetaObject::invokeMethod(grid, "positionViewAtBeginning");
        m_services->showLibrarySong();
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader11")));

        // It also drops a pick's mark: Return now takes the newly selected item live.
        m_services->pick(9);
        QTRY_VERIFY(item(window, "serviceTile9_0")->property("isSelected").toBool());
        m_services->select(7);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader7")));
        QMetaObject::invokeMethod(grid, "reveal", Q_ARG(int, 7), Q_ARG(int, 0));
        QTRY_VERIFY(shownIn(grid, "serviceTile7_0"));
        QVERIFY(!item(window, "serviceTile7_0")->property("isSelected").toBool());
        QMetaObject::invokeMethod(grid, "reveal", Q_ARG(int, 9), Q_ARG(int, 0));
        QTRY_VERIFY(shownIn(grid, "serviceTile9_0"));
        QVERIFY(!item(window, "serviceTile9_0")->property("isSelected").toBool());
    }

    // A pick puts the item's first slide at the top. This holds when the item is already selected
    // and when the operator comes back from a library song. A header has no slides, so its header
    // row goes to the top.
    void aPickPutsTheFirstSlideAtTheTop()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        m_services->select(4);
        QVERIFY(m_services->addHeader(m_services->openId(), "Sermon"));   // at 5, after the selected item
        QQuickItem *grid = item(window, "serviceGrid");
        m_services->pick(9);
        QTRY_VERIFY(firstSlideAtTop(grid, 9));
        m_services->pick(0);
        QTRY_VERIFY(firstSlideAtTop(grid, 0));

        m_services->pick(9);
        QTRY_VERIFY(firstSlideAtTop(grid, 9));
        QMetaObject::invokeMethod(grid, "positionViewAtBeginning");
        m_services->showLibrarySong();
        m_services->pick(9);
        QTRY_VERIFY(firstSlideAtTop(grid, 9));

        m_services->pick(5);
        QTRY_VERIFY(headerAtTop(grid, 5));
    }

    // The list and text views also mark the picked item's first slide.
    void aPickMarksTheFirstRow_data() { rowViews(); }
    void aPickMarksTheFirstRow()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        QQuickWindow *window = longServiceWindow(12, 6);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickItem *grid = item(window, "serviceGrid");
        m_services->pick(7);
        QTRY_VERIFY(firstSlideAtTop(grid, 7));
        QTRY_VERIFY(item(window, row + "7_0")->property("isSelected").toBool());
        QVERIFY(!item(window, row + "7_1")->property("isSelected").toBool());
    }

    // Every live change brings the live slide into view straight away, also right after the
    // operator scrolled or while a flick is still running (#184).
    void theViewFollowsTheLiveSlideRightAfterAScroll()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile0_0")));

        QVERIFY(QMetaObject::invokeMethod(grid, "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -3000)));
        QTRY_VERIFY(!grid->property("moving").toBool());
        QVERIFY(!shownIn(grid, "serviceTile0_1"));
        QVERIFY(m_services->goLive(0, 1));
        QTRY_VERIFY_WITH_TIMEOUT(shownIn(grid, "serviceTile0_1"), 1000);

        // A flick still running stops where the live slide is.
        QVERIFY(QMetaObject::invokeMethod(grid, "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -3000)));
        QTRY_VERIFY(grid->property("moving").toBool());
        QVERIFY(m_services->goLive(0, 2));
        QTRY_VERIFY(!grid->property("moving").toBool());
        QVERIFY(shownIn(grid, "serviceTile0_2"));
    }

    // A trackpad scroll to the bottom and back to the top stops at each end: no gap opens above
    // the first row or below the last. Rows keep their height as they're recycled (#184).
    void scrollingStopsAtTheEndsAndRowsKeepTheirHeight()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        const int rows = grid->property("count").toInt();
        const qreal end = grid->height() - grid->property("bottomMargin").toReal();
        qreal worstGap = 0;
        QHash<int, qreal> heights;
        QStringList changed;
        const auto measure = [&] {
            if (QQuickItem *first = placedItem(grid, 0))
                worstGap = std::max(worstGap, first->mapToItem(grid, QPointF()).y());
            if (QQuickItem *last = placedItem(grid, rows - 1))
                worstGap = std::max(worstGap, end - last->mapToItem(grid, QPointF(0, last->height())).y());
            for (int i = 0; i < rows; ++i) {
                QQuickItem *r = placedItem(grid, i);
                if (!r)
                    continue;
                if (heights.contains(i) && heights[i] != r->height())
                    changed << QStringLiteral("row %1: %2 -> %3").arg(i).arg(heights[i]).arg(r->height());
                heights[i] = r->height();
            }
        };
        trackpadScroll(window, grid, -80, 20, measure);
        QTRY_VERIFY(grid->property("atYEnd").toBool());
        trackpadScroll(window, grid, 80, 20, measure);
        QTRY_VERIFY(grid->property("atYBeginning").toBool());
        QVERIFY2(worstGap < 0.5, qPrintable(QStringLiteral("a %1 px gap past an end").arg(worstGap)));
        QCOMPARE(heights.size(), rows);
        QVERIFY2(changed.isEmpty(), qPrintable(changed.join(", ")));
    }

    // Rows are recycled: a long service makes a screenful of tiles, not one per slide, also
    // once scrolled to its end.
    void fiveHundredSlidesMakeFewTiles()
    {
        QQuickWindow *window = longServiceWindow(50, 10);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(serviceTile(window, 0, 0));
        const int atStart = tileCount(grid);
        QVERIFY2(atStart > 0 && atStart < 100, qPrintable(QString::number(atStart)));

        QQuickItem *last = serviceTile(window, 49, 9);
        QVERIFY(inView(grid, last));
        const int atEnd = tileCount(grid);
        QVERIFY2(atEnd < 100, qPrintable(QString::number(atEnd)));

        // A reused tile takes its new slide live, not the one it showed before.
        click(window, last);
        QCOMPARE(m_live->itemIndex(), 49);
        QCOMPARE(m_live->slideIndex(), 9);
        click(window, serviceTile(window, 48, 3));
        QCOMPARE(m_live->itemIndex(), 48);
        QCOMPARE(m_live->slideIndex(), 3);
        qInfo() << "tiles made for 500 slides:" << atStart << "at the start," << atEnd << "at the end";
    }

    // Looking at one service while another's item is on screen says which is live.
    void anotherServiceLiveIsNamed()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *banner = item(window, "liveElsewhere");
        QVERIFY(m_services->goLive(0));
        QVERIFY(!banner->isVisible());

        QVERIFY(m_services->createService("Evening"));
        QTRY_VERIFY(banner->isVisible());
        QVERIFY2(banner->property("text").toString().contains("Live: Sunday"),
                 qPrintable(banner->property("text").toString()));
        QCOMPARE(banner->property("tone").toString(), QStringLiteral("live"));
        m_live->goToBlack();   // it still names what's live, without the live color (#577)
        QCOMPARE(banner->property("tone").toString(), QStringLiteral("neutral"));
        QVERIFY(banner->property("text").toString().contains("Live: Sunday"));
        m_live->goToBlack();

        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_services->goLive(0));
        QTRY_VERIFY(!banner->isVisible());
    }

    // A song item's header opens its song in the editor.
    void editOnAHeaderEditsItsSong()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QMetaObject::invokeMethod(item(window, "serviceGrid"), "reveal", Q_ARG(int, 2), Q_ARG(int, -1));
        QVERIFY(!item(window, "gridEdit2")->isVisible());   // the Offering header has no song
        click(window, item(window, "gridEdit1"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QTRY_COMPARE(findItem(item(window, "editView"), "songTitle")->property("text").toString(),
                     QStringLiteral("Song 2"));
    }

    // #414 entry points. Each layer's button under the service opens its transition controls, whose
    // kind and length set the operator's transition in LiveState. "Template" unsets it.
    void theTransitionButtonsSetTheOperatorsTransitions()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *text = item(window, "contentOperatorTransition");
        QCOMPARE(text->property("text").toString(), QStringLiteral("Text: Template"));
        click(window, text);
        QQuickItem *popup = item(window, "contentTransitionControls");
        QTRY_VERIFY(popup->isVisible());

        choose(findItem(popup, "transitionKind"), "dip");
        QCOMPARE(m_live->operatorTransition(LiveState::Layer::Content), (std::optional(Transition{TransitionKind::Dip, 300})));
        QMetaObject::invokeMethod(findItem(popup, "transitionMs"), "valueEdited", Q_ARG(double, 800));
        QCOMPARE(m_live->operatorTransition(LiveState::Layer::Content), (std::optional(Transition{TransitionKind::Dip, 800})));
        QCOMPARE(text->property("text").toString(), QStringLiteral("Text: Dip · 800 ms"));
        choose(findItem(popup, "transitionKind"), "");
        QCOMPARE(m_live->operatorTransition(LiveState::Layer::Content), std::nullopt);
        QCOMPARE(m_live->operatorTransition(LiveState::Layer::Background), std::nullopt);

        QQuickItem *background = item(window, "backgroundOperatorTransition");
        click(window, background);
        QQuickItem *backgroundPopup = item(window, "backgroundTransitionControls");
        QTRY_VERIFY(backgroundPopup->isVisible());
        choose(findItem(backgroundPopup, "transitionKind"), "push");
        QCOMPARE(m_live->operatorTransition(LiveState::Layer::Background), (std::optional(Transition{TransitionKind::Push, 600})));
        QCOMPARE(background->property("text").toString(), QStringLiteral("Background: Push · 600 ms"));
    }

    // #414: Esc closes an open transition popover and nothing else. It mustn't clear the screen.
    void escClosesTheTransitionPopoverWithoutClearing()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 1));
        click(window, item(window, "contentOperatorTransition"));
        auto *popup = window->findChild<QObject *>("contentOperatorTransitionPopup");
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QVERIFY(!m_live->textCleared());
        QTest::keyClick(window, Qt::Key_Escape);   // closed: Esc is Clear All again
        QVERIFY(m_live->textCleared());
    }

    // #414: on a narrow window the transition buttons take a line of their own rather than run
    // under the view buttons; on a wide one they share the line.
    void theTransitionButtonsNeverOverlapTheViewButtons()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *transitions = item(window, "operatorTransitions");
        QQuickItem *picker = item(window, "serviceViewPicker");
        QQuickItem *bar = item(window, "serviceBar");
        window->resize(window->minimumWidth(), window->height());
        QTRY_VERIFY(bar->property("stacked").toBool());
        QVERIFY(!sceneRect(transitions).intersects(sceneRect(picker)));
        QVERIFY(sceneRect(bar).contains(sceneRect(transitions)));
        QVERIFY(sceneRect(bar).contains(sceneRect(picker)));
        window->resize(1800, window->height());
        QTRY_VERIFY(!bar->property("stacked").toBool());
        QVERIFY(!sceneRect(transitions).intersects(sceneRect(picker)));
    }

    // #414: the transitions stay under a library song, where the service's view buttons go.
    void theTransitionButtonsShowUnderALibrarySong()
    {
        QQuickWindow *window = serviceOperatorWindow();
        m_songs->select(m_songs->songs().first().toMap().value("id").toString());
        m_services->showLibrarySong();
        QTRY_VERIFY(item(window, "slideGrid")->isVisible());
        QVERIFY(item(window, "contentOperatorTransition")->isVisible());
        QVERIFY(!item(window, "serviceViewPicker")->isVisible());
    }

    // A library song the operator picks shows on its own, as before, and goes live from
    // there; picking an item brings the whole service back.
    void aLibrarySongStillShowsInTheLibraryGrid()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *serviceGrid = item(window, "serviceGrid");
        QQuickItem *libraryGrid = item(window, "slideGrid");
        QVERIFY(serviceGrid->isVisible());
        QVERIFY(!libraryGrid->isVisible());

        m_songs->select(m_songs->songs().first().toMap().value("id").toString());
        m_services->showLibrarySong();   // as picking it in the library does
        QTRY_VERIFY(libraryGrid->isVisible());
        QVERIFY(!serviceGrid->isVisible());
        click(window, tile(window, 1));
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->itemId(), QUuid());   // the library's song, not a service item

        click(window, item(window, "serviceItem3"));
        QTRY_VERIFY(serviceGrid->isVisible());
    }

    // A library song's grid has the same size control (#410). Its buttons resize the tiles.
    void theLibraryGridsSizeControlResizesItsTiles()
    {
        QQuickWindow *window = serviceOperatorWindow();
        m_songs->select(m_songs->songs().first().toMap().value("id").toString());
        m_services->showLibrarySong();
        QQuickItem *grid = item(window, "slideGrid");
        QTRY_VERIFY(grid->isVisible());
        QCOMPARE(grid->property("minTileWidth").toInt(), 220);
        click(window, item(window, "slideZoomIn"));
        QCOMPARE(grid->property("minTileWidth").toInt(), 250);
        click(window, item(window, "slideZoomOut"));
        click(window, item(window, "slideZoomOut"));
        QCOMPARE(grid->property("minTileWidth").toInt(), 190);
    }

    // #265: the live glow on a left-column tile isn't cut off by the grid's clip.
    void aLeftColumnLiveTileKeepsItsWholeGlow()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *libraryGrid = item(window, "slideGrid");
        m_songs->select(m_songs->songs().first().toMap().value("id").toString());
        m_services->showLibrarySong();
        QTRY_VERIFY(libraryGrid->isVisible());
        QTRY_VERIFY(findItem(libraryGrid, "slideTile0"));
        click(window, findItem(libraryGrid, "slideTile0"));
        QCOMPARE(m_live->slideIndex(), 0);

        QQuickItem *glow = findItem(findItem(libraryGrid, "slideTile0"), "liveGlow");
        QTRY_VERIFY(glow && glow->isVisible());
        const QRectF inGrid = glow->mapRectToItem(libraryGrid, QRectF(0, 0, glow->width(), glow->height()));
        QVERIFY2(QRectF(0, 0, libraryGrid->width(), libraryGrid->height()).contains(inGrid),
                 qPrintable(QStringLiteral("glow at %1,%2").arg(inGrid.x()).arg(inGrid.y())));
    }

    // Opening the live service again comes back to its live slide, not the top, so a click
    // there doesn't take another song live.
    void reopeningTheLiveServiceShowsItsLiveSlide()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        const QString sunday = m_services->openId();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(11, 5));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile11_5")));

        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->openService(sunday));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile11_5")));
        click(window, item(window, "serviceTile11_4"));
        QCOMPARE(m_live->itemIndex(), 11);
        QCOMPARE(m_live->slideIndex(), 4);
    }

    // A pick scrolls the picked item into view. The next slide change scrolls back to the live
    // slide and drops the pick's mark (#184, #512).
    void aPickThenNextScrollsToTheLiveSlide()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile0_0")));
        m_services->pick(7);
        QTRY_VERIFY(firstSlideAtTop(grid, 7));
        QVERIFY(!shownIn(grid, "serviceTile0_1"));
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(shownIn(grid, "serviceTile0_1"), 1000);

        QMetaObject::invokeMethod(grid, "reveal", Q_ARG(int, 7), Q_ARG(int, 0));
        QTRY_VERIFY(shownIn(grid, "serviceTile7_0"));
        QVERIFY(!item(window, "serviceTile7_0")->property("isSelected").toBool());
    }

    // The mark stays while items move with nothing new going live. The mark goes away when the
    // operator picks the live item (#512).
    void aPickKeepsItsMarkUntilTheLiveItemIsPicked()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 0));
        m_services->pick(7);
        QTRY_VERIFY(firstSlideAtTop(grid, 7));
        QVERIFY(m_services->moveItem(0, 3));   // the live item's index changes
        QTRY_COMPARE(grid->property("liveItem").toInt(), 3);
        QMetaObject::invokeMethod(grid, "reveal", Q_ARG(int, 7), Q_ARG(int, 0));
        QTRY_VERIFY(shownIn(grid, "serviceTile7_0"));
        QVERIFY(item(window, "serviceTile7_0")->property("isSelected").toBool());

        m_services->pick(3);
        QTRY_VERIFY(inView(grid, item(window, "serviceTile3_0")));
        QMetaObject::invokeMethod(grid, "reveal", Q_ARG(int, 7), Q_ARG(int, 0));
        QTRY_VERIFY(shownIn(grid, "serviceTile7_0"));
        QVERIFY(!item(window, "serviceTile7_0")->property("isSelected").toBool());
    }

    // Opening another service drops the mark, so it's gone on coming back (#512).
    void openingAnotherServiceDropsTheMark()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        const QString first = m_services->openId();
        m_services->pick(7);
        QTRY_VERIFY(item(window, "serviceTile7_0")->property("isSelected").toBool());

        QVERIFY(m_services->createService("Other"));
        QVERIFY(m_services->openService(first));
        QMetaObject::invokeMethod(grid, "reveal", Q_ARG(int, 7), Q_ARG(int, 0));
        QTRY_VERIFY(shownIn(grid, "serviceTile7_0"));
        QVERIFY(!item(window, "serviceTile7_0")->property("isSelected").toBool());
    }

    // In every view, the space between two items is wider than the space between one item's slides
    // (#568). The first header is at the top of the list. Headers with no slides between them
    // stay close together.
    void itemsStandApart_data() { allViews(); }
    void itemsStandApart()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = longServiceWindow(4, 5);
        window->resize(window->width(), 1400);   // tall enough to show items 0 and 1 whole
        QQuickItem *grid = item(window, "serviceGrid");
        const auto rect = [&](const QString &name) {
            QQuickItem *found = waitForPlacedNamed(grid, name);
            return found ? found->mapRectToItem(grid, QRectF(0, 0, found->width(), found->height())) : QRectF();
        };
        const auto header = [&](int i) { return rect(QStringLiteral("gridHeaderFill%1").arg(i)); };
        const auto slide = [&](int i) { return rect(QStringLiteral("%1%2_%3").arg(row).arg(0).arg(i)); };
        QTRY_VERIFY(header(1).height() > 0);
        QCOMPARE(header(0).top(), 0.0);

        if (view != ServiceGridSettings::Grid) {   // a row fills the width, as a header does
            QVERIFY(item(window, "gridHeaderFill0")->property("color").value<QColor>()
                    != item(window, row + "0_0")->property("color").value<QColor>());
        }

        const int columns = grid->property("columns").toInt();
        QVERIFY(columns < 5);   // so item 0 has a second row
        const qreal betweenSlides = slide(columns).top() - slide(0).bottom();
        const qreal betweenItems = header(1).top() - slide(4).bottom();
        QVERIFY2(betweenItems >= 1.5 * betweenSlides,
                 qPrintable(QStringLiteral("%1 px between items, %2 between slides").arg(betweenItems).arg(betweenSlides)));

        m_services->setCollapsed(itemField(0, "id"), true);
        QTRY_VERIFY(header(1).top() < header(0).bottom() + betweenSlides);
        QVERIFY(header(1).top() > header(0).bottom());   // but not touching
    }

    // Show's pane is a different shade from the sidebar and the right rail, for a service and for a
    // library song (#568). The tiles' corners use the pane's color, so no lighter corner shows.
    void thePaneStandsApartFromItsNeighbours()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const auto color = [](QQuickItem *i, const char *name) { return i->property(name).value<QColor>(); };
        const QColor pane = color(item(window, "showView"), "color");
        // The window's color at `dx` into an item, halfway down the item.
        const auto grabbed = [window](QQuickItem *i, qreal dx) {
            return pixelAt(window->grabWindow(), i->mapToScene(QPointF(dx, i->height() / 2)));
        };
        QTRY_COMPARE(grabbed(item(window, "showView"), 2), pane);
        QQuickItem *left = item(window, "sidebar");
        const QColor sidebar = grabbed(left, left->width() - 3);
        QVERIFY2(sidebar != pane, qPrintable(sidebar.name()));
        QCOMPARE(color(item(window, "rightRail"), "color"), sidebar);
        QCOMPARE(color(serviceTile(window, 0, 0), "matte"), pane);

        m_services->showLibrarySong();
        QTRY_VERIFY(item(window, "slideTile0")->isVisible());
        QCOMPARE(color(item(window, "slideTile0"), "matte"), pane);
        QTRY_COMPARE(grabbed(item(window, "slideTile0"), -3), pane);
    }

    // An item's header is a filled bar whose texts have a contrast of at least 4.5:1. Its fill differs
    // from the pane's color and from a service header's. A service header with no color also has a bar.
    // That bar is one shade lighter than an item's, so it still stands out more (#568).
    void anItemsHeaderIsAReadableBar()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const auto color = [](QQuickItem *i) { return i->property("color").value<QColor>(); };
        QQuickItem *bar = item(window, "gridHeaderFill1");
        QVERIFY(bar->isVisible());
        QVERIFY(color(bar) != color(item(window, "showView")));
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        for (const QVariant &entry : theme->property("headerColors").value<QJSValue>().toVariant().toList())
            QVERIFY(color(bar) != entry.toMap().value("color").value<QColor>());
        for (QQuickItem *text : {item(window, "gridHeaderTitle1"), findItem(item(window, "gridHeader1"), "slideCount")}) {
            const double contrast = contrastRatio(color(text), color(bar));
            QVERIFY2(contrast >= 4.5, qPrintable(QStringLiteral("%1: %2").arg(text->objectName()).arg(contrast)));
        }
        // "Not in library" shows only on an item whose song is gone, but its colors are always set.
        QQuickItem *missing = item(window, "gridHeaderMissing1");
        const double contrast = contrastRatio(missing->property("foregroundColor").value<QColor>(), over(color(missing), color(bar)));
        QVERIFY2(contrast >= 4.5, qPrintable(QStringLiteral("missing: %1").arg(contrast)));
        // The open Arrangements button, under the pointer after the click and then at rest.
        QQuickItem *button = item(window, "gridArrangements1");
        click(window, button);
        for (const bool hovered : {true, false}) {
            if (!hovered)
                QTest::mouseMove(window, sceneRect(item(window, "gridHeaderTitle1")).center().toPoint());
            QTRY_COMPARE(button->property("hovered").toBool(), hovered);
            const QColor fill = over(button->property("fillColor").value<QColor>(), color(bar));
            QVERIFY(fill != color(bar));
            const double ratio = contrastRatio(button->property("foregroundColor").value<QColor>(), fill);
            QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("Arrangements, hovered %1: %2").arg(hovered).arg(ratio)));
        }
        QMetaObject::invokeMethod(item(window, "serviceGrid"), "reveal", Q_ARG(int, 2), Q_ARG(int, -1));
        QQuickItem *divider = item(window, "gridHeaderFill2");   // Offering
        QVERIFY(divider->isVisible());
        QVERIFY(color(divider).lightness() > color(bar).lightness());
        QVERIFY(contrastRatio(color(item(window, "gridHeaderTitle2")), color(divider)) >= 4.5);
    }

    // At the smallest window size, the live item's header still shows its title, and its buttons
    // stay inside the bar (#568).
    void aHeaderFitsTheSmallestWindow()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_services->goLive(0, 0));
        QQuickItem *bar = item(window, "gridHeaderFill0");
        QQuickItem *title = item(window, "gridHeaderTitle0");
        QQuickItem *edit = item(window, "gridEdit0");
        window->resize(window->minimumSize());
        QTRY_VERIFY(item(window, "serviceBar")->property("stacked").toBool());
        QTRY_VERIFY2(title->width() >= 60, qPrintable(QString::number(title->width())));
        QTRY_VERIFY(sceneRect(bar).contains(sceneRect(edit)));
        QVERIFY(sceneRect(bar).contains(sceneRect(item(window, "gridArrangements0"))));
        QVERIFY(!findItem(edit, "buttonLabel")->isVisible());
        QCOMPARE(edit->property("text").toString(), QStringLiteral("Edit…"));   // still its accessible name
        QTest::mouseMove(window, sceneRect(edit).center().toPoint());
        QTRY_VERIFY(edit->findChild<QObject *>("buttonTooltip")->property("opened").toBool());

        window->resize(1400, window->height());
        QTRY_VERIFY(findItem(edit, "buttonLabel")->isVisible());
    }

    // The operator has scrolled an item's slides out of view, and only the space under them still
    // shows. The item whose header comes next then keeps its place on a view switch (#568).
    void theSpaceBetweenItemsDoesntCountAsAPlace()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(scrollHeaderTo(grid, 8, 14));
        click(window, item(window, "serviceViewText"));
        QTRY_VERIFY(headerAtTop(grid, 8));
    }

    // A collapsed item whose header is partly scrolled off still counts as the item at the top (#568).
    void aPartlyShownHeaderKeepsItsPlace()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        m_services->setCollapsed(itemField(8, "id"), true);
        QVERIFY(scrollHeaderTo(grid, 8, -25));
        click(window, item(window, "serviceViewText"));
        QTRY_VERIFY(headerAtTop(grid, 8));
    }

    // The rows now have several heights: a header, a header with its Arrangements bar open, a slide row
    // and an item's last slide row. At the smallest window size, a pick and the live slide still scroll
    // to the right place past an open Arrangements bar and a collapsed item (#568).
    void rowsOfSeveralHeightsStillScrollToTheRightPlace_data() { allViews(); }
    void rowsOfSeveralHeightsStillScrollToTheRightPlace()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        QQuickWindow *window = longServiceWindow(12, 5);
        gridSettings()->setView(ServiceGridSettings::View(view));
        window->resize(window->minimumSize());
        QTRY_VERIFY(item(window, "serviceBar")->property("stacked").toBool());
        QQuickItem *grid = item(window, "serviceGrid");
        grid->setProperty("openArrangementsItemId", itemField(3, "id"));
        m_services->setCollapsed(itemField(5, "id"), true);

        m_services->pick(7);
        QTRY_VERIFY(firstSlideAtTop(grid, 7));
        m_services->pick(3);
        QTRY_VERIFY(firstSlideAtTop(grid, 3));
        m_services->pick(5);
        QTRY_VERIFY(headerAtTop(grid, 5));
        QVERIFY(m_services->goLive(10, 4));
        QTRY_VERIFY(shownIn(grid, row + "10_4"));
        QVERIFY(m_services->goLive(2, 0));
        QTRY_VERIFY(shownIn(grid, row + "2_0"));
    }

    // The size control under the service resizes the grid's tiles and saves the size (#410).
    void theSizeControlResizesTheTiles()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *grid = item(window, "serviceGrid");
        click(window, item(window, "serviceZoomIn"));
        QCOMPARE(gridSettings()->tileWidth(), 250);
        click(window, item(window, "serviceZoomOut"));
        click(window, item(window, "serviceZoomOut"));
        QCOMPARE(gridSettings()->tileWidth(), 190);
        QTRY_VERIFY(serviceTile(window, 0, 0)->width() >= 190);
        const int columns = grid->property("columns").toInt();

        gridSettings()->setTileWidth(gridSettings()->maxTileWidth());
        QTRY_VERIFY(grid->property("columns").toInt() < columns);
        QVERIFY(serviceTile(window, 0, 0)->width() >= gridSettings()->maxTileWidth());
    }

    // The view buttons under the service switch between grid, list and text, and save the choice.
    void theViewButtonsSwitchTheView()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, item(window, "serviceViewList"));
        QCOMPARE(gridSettings()->view(), ServiceGridSettings::List);
        QVERIFY(serviceTile(window, 1, 2, "serviceListRow"));
        QVERIFY(!item(window, "serviceZoomSlider")->isVisible());   // the size is the grid's

        click(window, item(window, "serviceViewText"));
        QCOMPARE(gridSettings()->view(), ServiceGridSettings::Text);
        QVERIFY(serviceTile(window, 1, 2, "serviceTextRow"));

        click(window, item(window, "serviceViewGrid"));
        QCOMPARE(gridSettings()->view(), ServiceGridSettings::Grid);
        QVERIFY(serviceTile(window, 1, 2));
        QVERIFY(item(window, "serviceZoomSlider")->isVisible());
    }

    void clickingARowGoesLive_data() { rowViews(); }
    // A row in the list or text view does what its tile does. A row from another item takes that
    // item live at the row's slide. A row in the live item moves to its slide within the item.
    void clickingARowGoesLive()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 2, row));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 2);
        click(window, serviceTile(window, 1, 0, row));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        click(window, serviceTile(window, 4, 1, row));   // past the Offering header
        QCOMPARE(m_live->itemIndex(), 4);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // A slide whose text the audience output cuts off has a warning mark that says what is cut (#583). The
    // mark takes no clicks, so a click on it takes the slide live.
    void aSlideWithCutTextIsMarked_data()
    {
        rowViews();
        QTest::newRow("grid") << int(ServiceGridSettings::Grid) << "serviceTile";
    }

    void aSlideWithCutTextIsMarked()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_services->addText(m_services->openId(), "Short", "Welcome"));
        QVERIFY(m_services->addText(m_services->openId(), "Long", QStringList(200, "far too many words for one slide").join(' ')));
        const auto itemTitled = [&](const QString &title) {
            int index = 0;
            while (index < m_services->items().size() && itemField(index, "title") != title)
                ++index;
            return index;
        };
        const int tooLong = itemTitled("Long");
        m_services->pick(tooLong);
        QTRY_VERIFY(serviceTile(window, tooLong, 0, row));
        QQuickItem *badge = findItem(serviceTile(window, tooLong, 0, row), "cutTextBadge");
        QVERIFY(badge);
        QTRY_VERIFY(badge->property("active").toBool());
        QVERIFY(!findItem(serviceTile(window, itemTitled("Short"), 0, row), "cutTextBadge")->property("active").toBool());

        auto *toolTip = badge->findChild<QObject *>("cutTextToolTip");
        QVERIFY(toolTip);
        // The text view places the mark on the next layout pass, so each try moves the mouse to where it is
        // now.
        QPoint centre;
        const auto hoverShowsToolTip = [&] {
            centre = sceneRect(badge).center().toPoint();
            QTest::mouseMove(window, centre);
            return toolTip->property("visible").toBool();
        };
        QTRY_VERIFY(hoverShowsToolTip());
        QCOMPARE(toolTip->property("text").toString(), QStringLiteral("The end of the text is cut off on the screen."));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre);
        QCOMPARE(m_live->itemIndex(), tooLong);
    }

    // #577: after a clear or a cover, the mark says so instead of LIVE. It changes at once and has
    // none of LIVE's orange. tst_livemark tests the rule.
    void theLiveSlidesMarkFollowsClearsAndCovers_data()
    {
        rowViews();
        QTest::newRow("grid") << int(ServiceGridSettings::Grid) << "serviceTile";
    }
    void theLiveSlidesMarkFollowsClearsAndCovers()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 0, row));
        QQuickItem *slide = serviceTile(window, 1, 0, row);
        QTRY_VERIFY(slide->property("isCurrent").toBool());
        QQuickItem *badge = findItem(slide, "liveBadge");
        QVERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("LIVE"));
        QVERIFY(badge->property("filled").toBool());
        // The frame drawn around the slide. It belongs to the tile, or to the row in the text view.
        QQuickItem *tileFrame = findItem(slide, "stateBorder");
        const auto frameColor = [&] {
            auto *border = (tileFrame ? tileFrame : slide)->property("border").value<QObject *>();
            return border->property("color").value<QColor>();
        };
        const QColor orange("#FF7A2F");
        QCOMPARE(frameColor(), orange);

        QTest::keyClick(window, Qt::Key_C);
        QCOMPARE(badge->property("text").toString(), QStringLiteral("CLEARED"));
        QVERIFY(badge->isVisible());
        QVERIFY(!badge->property("filled").toBool());
        QVERIFY(badge->property("tone").toString() != QStringLiteral("live"));
        QVERIFY(frameColor() != orange);
        if (QQuickItem *glow = findItem(slide, "liveGlow"))
            QVERIFY(!glow->isVisible());
        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(badge->property("text").toString(), QStringLiteral("BLACK"));

        click(window, slide);   // live again, and uncovered
        QCOMPARE(badge->property("text").toString(), QStringLiteral("LIVE"));
        QCOMPARE(frameColor(), orange);
        QVERIFY(serviceTile(window, 1, 1, row)->property("isNext").toBool());
    }

    void theItemHeadersMarkFollowsClearsAndCovers()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 0));
        QQuickItem *badge = item(window, "gridHeaderLive1");
        QTRY_VERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("LIVE"));
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("CLEARED"));
        QVERIFY(!badge->property("filled").toBool());
        QVERIFY(!item(window, "gridHeaderLive0")->isVisible());
    }

    void rowsMarkLiveAndNextAndKeysStep_data() { rowViews(); }
    void rowsMarkLiveAndNextAndKeysStep()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 2, row));   // Song 2's last slide
        QTRY_VERIFY(serviceTile(window, 1, 2, row)->property("isCurrent").toBool());
        QVERIFY(serviceTile(window, 3, 0, row)->property("isNext").toBool());   // Song 3, past Offering
        // The first slide of a group shows the letter that Shift jumps to (#429).
        QVERIFY(findItem(serviceTile(window, 1, 0, row), "hotKeyBadge")->isVisible());
        QVERIFY(!findItem(serviceTile(window, 1, 1, row), "hotKeyBadge")->isVisible());

        // The click gave the list focus, and the arrow keys still step through slides.
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(m_live->itemIndex(), 3);
        QCOMPARE(m_live->slideIndex(), 0);
        QTRY_VERIFY(serviceTile(window, 3, 0, row)->property("isCurrent").toBool());
        QVERIFY(!serviceTile(window, 1, 2, row)->property("isCurrent").toBool());
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    void headersStayDividers_data() { rowViews(); }
    // Headers are dividers in every view. Each header gets a header row, never a slide row, and
    // collapsing a header hides its item's rows.
    void headersStayDividers()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        window->resize(window->width(), 1400);   // tall enough to show items 0 to 2
        QVERIFY(item(window, "gridHeader2"));   // Offering
        QTRY_COMPARE(shownTiles(window, 1, row), 3);
        QCOMPARE(shownTiles(window, 2, row), 0);
        click(window, item(window, "gridCollapse1"));
        QTRY_COMPARE(shownTiles(window, 1, row), 0);
    }

    // Switching the view or the tile size scrolls the live slide back into view, wherever its row
    // now is.
    void switchingTheViewKeepsTheLiveSlideInView()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(10, 3));
        QTRY_VERIFY(shownIn(grid, "serviceTile10_3"));
        click(window, item(window, "serviceViewText"));
        QTRY_VERIFY(shownIn(grid, "serviceTextRow10_3"));
        click(window, item(window, "serviceViewList"));
        QTRY_VERIFY(shownIn(grid, "serviceListRow10_3"));
        click(window, item(window, "serviceViewGrid"));
        QTRY_VERIFY(shownIn(grid, "serviceTile10_3"));
    }

    // A tile size that changes the grid's columns moves every row, so the live slide is brought
    // back into view. One that leaves the columns as they were moves nothing, and the operator's
    // scroll stays put (#410).
    void aTileSizeThatChangesTheColumnsKeepsTheLiveSlideInView()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(10, 3));
        QTRY_VERIFY(shownIn(grid, "serviceTile10_3"));
        QMetaObject::invokeMethod(grid, "positionViewAtBeginning");
        QTRY_VERIFY(!shownIn(grid, "serviceTile10_3"));

        const int columns = grid->property("columns").toInt();
        const qreal scrolled = grid->property("contentY").toReal();
        click(window, item(window, "serviceZoomIn"));
        QCOMPARE(gridSettings()->tileWidth(), 250);
        QCOMPARE(grid->property("columns").toInt(), columns);   // the window fits as many
        QTest::qWait(100);
        QCOMPARE(grid->property("contentY").toReal(), scrolled);

        click(window, item(window, "serviceZoomOut"));
        click(window, item(window, "serviceZoomOut"));
        QVERIFY(grid->property("columns").toInt() > columns);
        QTRY_VERIFY(shownIn(grid, "serviceTile10_3"));
    }

    // Clicking the view already shown changes nothing, so the operator's scroll stays put.
    void clickingTheShownViewMovesNothing()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(10, 3));
        QTRY_VERIFY(shownIn(grid, "serviceTile10_3"));
        QMetaObject::invokeMethod(grid, "positionViewAtBeginning");
        QTRY_VERIFY(!shownIn(grid, "serviceTile10_3"));
        const qreal scrolled = grid->property("contentY").toReal();
        click(window, item(window, "serviceViewGrid"));
        QTest::qWait(100);
        QCOMPARE(grid->property("contentY").toReal(), scrolled);
    }

    // With nothing live, a view switch, or a tile size that changes the columns, keeps the item at
    // the top of the view at the top.
    void switchingTheViewKeepsTheOperatorsPlace()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        const int header = rowOf(grid, 8, -1);
        QMetaObject::invokeMethod(grid, "positionViewAtIndex", Q_ARG(int, header), Q_ARG(int, 0));   // ListView.Beginning
        QTRY_VERIFY(headerAtTop(grid, 8));

        for (const char *view : {"serviceViewText", "serviceViewList", "serviceViewGrid"}) {
            click(window, item(window, view));
            QTRY_VERIFY2(headerAtTop(grid, 8), view);
        }

        const int columns = grid->property("columns").toInt();
        click(window, item(window, "serviceZoomOut"));
        click(window, item(window, "serviceZoomOut"));
        QVERIFY(grid->property("columns").toInt() > columns);
        QTRY_VERIFY(headerAtTop(grid, 8));
        // And the other way, to one column.
        for (int i = 0; i < 6; ++i)
            click(window, item(window, "serviceZoomIn"));
        QCOMPARE(grid->property("columns").toInt(), 1);
        QTRY_VERIFY(headerAtTop(grid, 8));
    }

    // A layout pass can leave the view a fraction of a pixel above the row at its top, so the row
    // before it shows less than a pixel. A view switch or a zoom still keeps the row the operator
    // sees at the top (#503).
    void aSubPixelScrollKeepsTheOperatorsPlace()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        // Puts the last row of item 7 at the top, then scrolls down to half a pixel above header 8.
        // The row is placed before the scroll, so the view has built it and it shows the half pixel.
        // While the view builds rows, the setter undoes the first scroll. Calling forceLayout first
        // doesn't help, so the scroll repeats until header 8 sits less than a pixel below the top.
        // The caller clicks right after, with no events processed in between, so the half pixel is
        // still there for the click.
        const auto nudgeAboveHeader8 = [grid] {
            const int header = rowOf(grid, 8, -1);
            QMetaObject::invokeMethod(grid, "positionViewAtIndex", Q_ARG(int, header - 1), Q_ARG(int, 0));   // ListView.Beginning
            if (!QTest::qWaitFor([grid, header] { return placedItem(grid, header - 1) && placedItem(grid, header); }))
                return false;
            const auto scrolled = [grid, header] {
                QQuickItem *row = placedItem(grid, header);
                if (!row)
                    return false;
                grid->setProperty("contentY", row->y() - 0.5);
                row = placedItem(grid, header);   // the scroll can rebuild rows
                const qreal top = row ? row->mapToItem(grid, QPointF(0, 0)).y() : -1;
                return top > 0 && top < 1;
            };
            return QTest::qWaitFor(scrolled) && placedItem(grid, header - 1);
        };

        QVERIFY(nudgeAboveHeader8());
        click(window, item(window, "serviceViewList"));
        QTRY_VERIFY(headerAtTop(grid, 8));

        click(window, item(window, "serviceViewGrid"));
        QVERIFY(nudgeAboveHeader8());
        const int columns = grid->property("columns").toInt();
        click(window, item(window, "serviceZoomOut"));
        click(window, item(window, "serviceZoomOut"));
        QVERIFY(grid->property("columns").toInt() > columns);
        QTRY_VERIFY(headerAtTop(grid, 8));
    }

    // A library song live while a service is open is named too: Next steps it, not the service.
    void aLiveLibrarySongIsNamed()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *banner = item(window, "liveElsewhere");
        QVERIFY(!banner->isVisible());
        QVERIFY(m_songs->goLive(0));   // the library's selected song, Song 4
        QTRY_VERIFY(banner->isVisible());
        QVERIFY2(banner->property("text").toString().contains("Live: Song 4"),
                 qPrintable(banner->property("text").toString()));

        QVERIFY(m_services->goLive(0));
        QTRY_VERIFY(!banner->isVisible());
    }

    void aMediaTileShowsItsThumbnail_data() { tileViews(); }
    // A media item's tile shows the media's thumbnail (#407) instead of "Blank". This holds in the
    // grid and in the list view's thumbnails.
    void aMediaTileShowsItsThumbnail()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        const QString still = importStill("Countdown.png", Qt::red);
        QVERIFY(m_services->addMedia(m_services->openId(), still, "Countdown", 5));

        QQuickItem *tile = serviceTile(window, 5, 0, row);
        QQuickItem *picture = findItem(tile, "slideStill");
        QVERIFY(picture);
        QCOMPARE(picture->property("source").toUrl(), media()->asset(still).value("thumbnail").toUrl());
        QTRY_COMPARE(picture->property("status").toInt(), 1);   // Image.Ready
        QVERIFY(picture->isVisible());
        QVERIFY(!findItem(tile, "blankCaption")->isVisible());
    }

    void aTileMarksAFileInICloud_data() { allViews(); }
    // #631: the mark disappears by itself when the file arrives.
    void aTileMarksAFileInICloud()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        const QString still = importStill("Countdown.png", Qt::blue);
        QVERIFY(m_services->addMedia(m_services->openId(), still, "Countdown", 5));
        QTRY_VERIFY(!m_services->preflightChecking());

        QQuickItem *tile = serviceTile(window, 5, 0, row);
        QQuickItem *mark = findItem(tile, "inCloudMark");
        QVERIFY(mark);
        QVERIFY(!mark->isVisible());
        QVERIFY(quietMediaDownload(*m_engine));
        media()->noteInCloud(QUuid::fromString(still));
        QTRY_VERIFY(mark->isVisible());
        QObject *tooltip = mark->findChild<QObject *>("inCloudToolTip");
        QVERIFY(tooltip);
        // The text view's layout moves the mark into place after it appears.
        QTRY_VERIFY((QTest::mouseMove(window, centre(mark)), tooltip->property("visible").toBool()));
        QCOMPARE(tooltip->property("text").toString(),
                 QStringLiteral("\"Countdown.png\" is still in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it."));
        snapshot(window, QStringLiteral("show-in-icloud-") + QTest::currentDataTag());
        media()->setInCloud({});
        QTRY_VERIFY(!mark->isVisible());
    }

    void aTileScalesItsPictureAsTheFileSays_data() { tileViews(); }
    // #420: changing a file's scaling updates the open tile, which crops or fits as the output does.
    void aTileScalesItsPictureAsTheFileSays()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        const QString still = importStill("Baptism.png", Qt::red);
        QVERIFY(m_services->addMedia(m_services->openId(), still, "Baptism", 5));
        const auto fillMode = [&] {
            return findItem(serviceTile(window, 5, 0, row), "slideStill")->property("fillMode").toInt();
        };
        QCOMPARE(fillMode(), 2);   // Image.PreserveAspectCrop
        QVERIFY(media()->setScaling(still, "fit"));
        QTRY_COMPARE(fillMode(), 1);   // Image.PreserveAspectFit
    }

    // The text view has no thumbnails, so a media item's row shows the media's kind, length, and
    // trouble (#407) instead of "Blank".
    void aMediaRowInTheTextViewNamesItsMedia()
    {
        gridSettings()->setView(ServiceGridSettings::Text);
        QQuickWindow *window = serviceOperatorWindow();
        const QString clip = importFile(QStringLiteral(FIXTURES_DIR "/media/h264-320x180-30fps-2s.mp4"));
        QVERIFY(m_services->addMedia(m_services->openId(), clip, "Clip", 5));
        QQuickItem *text = findItem(serviceTile(window, 5, 0, "serviceTextRow"), "rowText");
        QVERIFY(text);
        QCOMPARE(text->property("text").toString(), QStringLiteral("Video · 0:02"));

        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(QFile::remove(checkMedia(media()->snapshot(), QUuid::fromString(clip)).path));
        QVERIFY(m_services->runPreflight(m_services->openId()));
        QTRY_COMPARE(findItem(serviceTile(window, 5, 0, "serviceTextRow"), "rowText")->property("text").toString(),
                     QStringLiteral("Video · 0:02 · Missing"));
    }

    void aTilesBottomCornersShowWhatsBehindIt_data() { tileViews(); }
    // A tile's bottom corners are rounded (#407 review): outside their curve the color behind the
    // tile shows, not its picture or its card. In the list view that's the row's color.
    void aTilesBottomCornersShowWhatsBehindIt()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_services->addMedia(m_services->openId(), importStill("Dawn.png", Qt::white), "Dawn", 5));
        QQuickItem *shown = serviceTile(window, 5, 0, row);
        QQuickItem *tile = view == ServiceGridSettings::Grid ? shown : findItem(shown, "serviceListTile");
        QVERIFY(tile);
        QTRY_COMPARE(findItem(tile, "slideStill")->property("status").toInt(), 1);   // Image.Ready
        const QColor matte = tile->property("matte").value<QColor>();
        if (view == ServiceGridSettings::List)
            QCOMPARE(matte, shown->property("color").value<QColor>());

        const auto pixel = [tile](const QImage &image, QPointF at) { return pixelAt(image, tile->mapToScene(at)); };
        const qreal bottom = tile->height() - 1;
        QImage image;
        QTRY_VERIFY((image = window->grabWindow(), pixel(image, {tile->width() / 2, bottom - 20}) == QColor(Qt::white)));
        QCOMPARE(pixel(image, {0, bottom}), matte);
        QCOMPARE(pixel(image, {tile->width() - 1, bottom}), matte);
    }

    // A song slide's tile doesn't draw a background the slide inherits, here the service's default.
    // The tile draws its text on a blank background (#513). The audience output still shows the
    // default.
    void aSongTileWithoutItsOwnBackgroundIsBlank()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_services->setServiceBackground(m_services->openId(), importStill("Dawn.png", Qt::darkGreen)));
        QQuickItem *tile = serviceTile(window, 0, 1);
        QCOMPARE(findItem(tile, "slideStill")->property("source").toUrl(), QUrl());
        // A point inside the preview's bottom-left corner, clear of the corner's curve and the text.
        const QPointF at = tile->mapToScene({16.0, tile->height() - 16.0});
        QTest::qWait(200);   // a still would have loaded by now
        QCOMPARE(pixelAt(window->grabWindow(), at), QColor(Qt::black));
    }

    // A song item's tiles draw its own solid color background (#399) under the text.
    void aSongTileDrawsItsItemsColorBackground()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const QString item = m_services->items()[0].toMap().value("id").toString();
        QVERIFY(m_services->setItemBackground(m_services->openId(), item, "#008000"));
        QQuickItem *tile = serviceTile(window, 0, 1);
        QTRY_VERIFY(findItem(tile, "slideColor")->isVisible());
        const QPointF at = tile->mapToScene({16.0, tile->height() - 16.0});
        QTRY_COMPARE(pixelAt(window->grabWindow(), at), QColor("#008000"));
    }

    // Media dragged from the media bin onto a song slide's tile becomes the background set on that
    // slide (#513). The drop goes through the song editor, as in Edit, and the tile draws the new
    // background. Edit then opens on the dropped song, though another item was picked before.
    void droppingMediaOnASlideSetsItsBackground()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const QString still = importStill("Dawn.png", Qt::darkGreen);
        m_services->pick(1);   // Song 2, in the sidebar
        click(window, item(window, "mediaTab"));
        QQuickItem *from = item(window, "mediaTile0");
        QQuickItem *tile = serviceTile(window, 0, 1);
        const QPoint start = from->mapToScene(QPointF(from->width() / 2, from->height() / 2)).toPoint();
        const QPoint end = tile->mapToScene(QPointF(tile->width() / 2, tile->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(window, start + (end - start) * step / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);

        QTRY_COMPARE(findItem(serviceTile(window, 0, 1), "slideStill")->property("source").toUrl(),
                     media()->asset(still).value("thumbnail").toUrl());
        const QStringList key = m_services->slidesFor(0).value(1).toMap().value("slideKey").toString().split('/');
        const Song song = *m_songs->loadSong(QUuid::fromString(itemField(0, "songId")));
        QCOMPARE(overrideBackground(song.group(QUuid::fromString(key[0]))->slideOverride(key[1].toInt())).mediaAsset(),
                 QUuid::fromString(still));
        QCOMPARE(findItem(serviceTile(window, 0, 0), "slideStill")->property("source").toUrl(), QUrl());

        QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, QStringLiteral("edit")));
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(session);
        QCOMPARE(session->songId(), itemField(0, "songId"));
        QCOMPARE(session->selectedKeys(), QStringList{key.join('/')});
        QVERIFY(session->canUndo());
    }

    // Right-clicking a song slide's tile opens the slide menu on that slide (#514). Its Disable item
    // calls the song editor, which stores the slide as disabled. The grid still lists the slide, with
    // no live index (#533).
    void aTilesMenuDisablesItsSlide()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        QVERIFY(menu);
        const qsizetype slides = m_services->slidesFor(0).size();
        const QString key = m_services->slidesFor(0).value(1).toMap().value("slideKey").toString();
        QVERIFY(disableThroughMenu(window, 0, 1));
        auto *session = window->findChild<SongEditor *>();
        QCOMPARE(session->songId(), itemField(0, "songId"));
        QCOMPARE(session->selectedKeys(), QStringList{key});
        QCOMPARE(m_services->slidesFor(0).size(), slides);

        // A slide that isn't a song slide opens its item's menu, and the session keeps its slide (#570).
        QVERIFY(m_services->addMedia(m_services->openId(), importStill("Dawn.png", Qt::darkGreen), "Dawn", 5));
        QQuickItem *media = serviceTile(window, 5, 0);
        QVERIFY(media);
        QVERIFY(clickCentre(window, media, Qt::RightButton));
        QTRY_VERIFY(window->findChild<QObject *>("slideItemMenu")->property("opened").toBool());
        QVERIFY(!menu->property("visible").toBool());
        QCOMPARE(session->selectedKeys(), QStringList{key});
    }

    // On a disabled slide's tile, the menu's Disable item reads Enable. It enables the slide, which
    // goes back among the slides that go live (#533).
    void aDisabledTilesMenuEnablesIt()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(disableThroughMenu(window, 0, 1));
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        QVERIFY(clickCentre(window, serviceTile(window, 0, 1), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QQuickItem *enable = popupItem(menu, "showSlideMenuDisable");
        QCOMPARE(enable->property("text").toString(), QStringLiteral("Enable"));

        QVERIFY(clickCentre(window, enable));
        auto *session = window->findChild<SongEditor *>();
        QTRY_VERIFY(session->slideEnabled());
        QVERIFY(session->flush());
        QTRY_COMPARE(m_services->slidesFor(0).value(1).toMap().value("liveIndex").toInt(), 1);
    }

    // A disabled slide's tile or row is dimmed and has no slide number. A click on it takes nothing
    // live (#533). The tiles after it get numbers and live marks as LiveState counts slides, and
    // the item's header counts slides the same way. The arrow keys skip it.
    void aDisabledSlideIsDimmedAndCantGoLive_data() { allViews(); }
    void aDisabledSlideIsDimmedAndCantGoLive()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(disableThroughMenu(window, 0, 1, row));
        QQuickItem *disabled = serviceTile(window, 0, 1, row);
        QTRY_VERIFY(disabled->property("dimmed").toBool());
        QCOMPARE(disabled->property("slideNumber").toInt(), 0);
        QCOMPARE(serviceTile(window, 0, 2, row)->property("slideNumber").toInt(), 2);
        // The header counts the slides as the tiles are numbered, and notes the disabled one.
        QTRY_COMPARE(findItem(item(window, "gridHeader0"), "slideCount")->property("text").toString(),
                     QStringLiteral("2 slides · 1 off"));

        click(window, disabled);
        QCOMPARE(m_live->slideIndex(), -1);
        click(window, serviceTile(window, 0, 0, row));
        QTRY_VERIFY(serviceTile(window, 0, 0, row)->property("isCurrent").toBool());
        QVERIFY(serviceTile(window, 0, 2, row)->property("isNext").toBool());
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(m_live->slideIndex(), 1);
        QTRY_VERIFY(serviceTile(window, 0, 2, row)->property("isCurrent").toBool());
        QVERIFY(!disabled->property("isCurrent").toBool());
    }

    // Delete asks before it deletes a tile that was picked without going live (#557). A click on a
    // disabled slide picks it that way, and so does a right-click on any slide. Delete leaves a slide
    // alone when a click took it live, or when removing it would change what's on air.
    void theDeleteKeyDeletesATilePickedWithoutGoingLive_data() { rowViews(); }
    void theDeleteKeyDeletesATilePickedWithoutGoingLive()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *dialog = window->findChild<QObject *>("showSlideDeleteDialog");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && dialog && session);
        const qsizetype slides = m_services->slidesFor(0).size();
        QVERIFY(disableThroughMenu(window, 0, 2, row));

        click(window, serviceTile(window, 0, 1, row));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!dialog->property("visible").toBool());

        const auto pickWithMenu = [&](int slide) {
            return clickCentre(window, serviceTile(window, 0, slide, row), Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); })
                   && QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
        };
        for (const int onAir : {0, 1}) {   // slide 0 is before the live one in its group
            QVERIFY(pickWithMenu(onAir));
            QTest::keyClick(window, Qt::Key_Delete);
            QVERIFY(!dialog->property("visible").toBool());
        }

        click(window, serviceTile(window, 0, 2, row));   // the disabled one
        QTRY_VERIFY(serviceTile(window, 0, 2, row)->property("isSelected").toBool());
        QTest::keyClick(window, Qt::Key_Backspace);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(m_services->slidesFor(0).size(), slides);
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QVERIFY(session->flush());
        QTRY_COMPARE(m_services->slidesFor(0).size(), slides - 1);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // When the session refuses to select the right-clicked slide, every item is disabled, even with
    // that key still selected from before: the open song may then differ from the stored one the tile
    // shows, so the key could name another slide (#514).
    void aRefusedSelectionDisablesTheMenu()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && session);
        QQuickItem *tile = serviceTile(window, 0, 1);
        QVERIFY(clickCentre(window, tile, Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QMetaObject::invokeMethod(menu, "close");
        QTRY_VERIFY(!menu->property("visible").toBool());

        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        session->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));   // held by the busy library
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
        QVERIFY(clickCentre(window, tile, Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(session->selectedKeys(), QStringList{m_services->slidesFor(0).value(1).toMap().value("slideKey").toString()});
        QVERIFY(!popupItem(menu, "showSlideMenuDisable")->isEnabled());
        QVERIFY(other.releaseLock());
    }

    // Group never takes a group's only slide, since that deletes the group from the song with no
    // confirm. It offers only the groups this item shows, so the slide can't vanish from the
    // service (#514).
    void theGroupMenuKeepsTheSlideInTheService()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *groupMenu = window->findChild<QObject *>("showSlideMenuGroup");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && groupMenu && session);
        const auto openOn = [&](int slide) {
            return clickCentre(window, serviceTile(window, 0, slide), Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
        };
        QVERIFY(openOn(2));   // the Chorus's only slide
        QVERIFY(!submenuItem(menu, groupMenu)->isEnabled());
        QMetaObject::invokeMethod(menu, "close");
        QTRY_VERIFY(!menu->property("visible").toBool());

        // This item shows only Verse 1.
        session->setSongId(itemField(0, "songId"));
        const QString verseOnly = session->addArrangement("Verse only");
        session->removeStep(1);
        QVERIFY(session->flush());
        QVERIFY(m_services->setItemArrangement(m_services->openId(), itemField(0, "id"), verseOnly));
        QTRY_COMPARE(m_services->slidesFor(0).size(), 2);

        QVERIFY(openOn(0));
        QVERIFY(clickCentre(window, submenuItem(menu, groupMenu)));
        QTRY_VERIFY(groupMenu->property("opened").toBool());
        QVERIFY(popupItem(groupMenu, "showSlideMenuGroup_Verse 1")->isEnabled());
        QVERIFY(!popupItem(groupMenu, "showSlideMenuGroup_Chorus")->isEnabled());
    }

    // A service item's own background shows over a slide's, so Add Media Action is off for its
    // slides, and its tooltip says why (#514).
    void addMediaIsOffWhenTheItemHasItsOwnBackground()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        QVERIFY(menu);
        QVERIFY(m_services->setItemBackground(m_services->openId(), itemField(0, "id"),
                                              importStill("Dawn.png", Qt::darkGreen)));
        QVERIFY(clickCentre(window, serviceTile(window, 0, 0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QQuickItem *media = popupItem(menu, "showSlideMenuMedia");
        QVERIFY(!media->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuDisable")->isEnabled());

        QTest::mouseMove(window, centreOf(*media));
        auto *tip = media->findChild<QObject *>("menuItemToolTip");
        QVERIFY(tip);
        QTRY_VERIFY(tip->property("visible").toBool());
        QVERIFY(tip->property("text").toString().contains("own background"));
    }

    // Each other item of the slide menu calls its action (#514). The C++ cases are in tst_songeditor.
    void eachSlideMenuItemReachesItsAction()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && session);
        const auto openOn = [&](int slide) {
            return clickCentre(window, serviceTile(window, 0, slide), Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
        };
        const auto opens = [&](const char *itemName, const char *dialogName) {
            auto *dialog = window->findChild<QObject *>(dialogName);
            if (!openOn(0) || !dialog || !clickCentre(window, popupItem(menu, itemName))
                || !QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); }))
                return false;
            QMetaObject::invokeMethod(dialog, "close");
            return QTest::qWaitFor([dialog] { return !dialog->property("visible").toBool(); });
        };
        QVERIFY(opens("showSlideMenuTransitions", "showSlideTransitionDialog"));
        QVERIFY(opens("showSlideMenuMedia", "showSlideMenuBackgroundPicker"));

        // Themes (#531): an entry sets the slide's own template, and the first entry clears it.
        auto *themes = menu->findChild<QObject *>("showSlideMenuThemes");
        const QString lyrics = builtInLyricsTemplateId().toString(QUuid::WithoutBraces);
        const auto pickTheme = [&](const QString &entry) {
            if (!openOn(0) || !clickCentre(window, submenuItem(menu, themes))
                || !QTest::qWaitFor([themes] { return themes->property("opened").toBool(); }))
                return false;
            // Offscreen, clicking a submenu's item doesn't trigger it, as with Group below.
            return QMetaObject::invokeMethod(popupItem(themes, entry), "triggered");
        };
        QVERIFY(pickTheme("showSlideMenuTheme_" + lyrics));
        QTRY_COMPARE(session->slideTemplateId(), lyrics);
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QVERIFY(pickTheme("showSlideMenuThemeOwn"));
        QTRY_VERIFY(session->slideTemplateId().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));

        QVERIFY(openOn(0));
        QVERIFY(!popupItem(menu, "showSlideMenuPasteStyle")->isEnabled());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuCopyStyle")));
        QTRY_VERIFY(session->hasCopiedStyle());

        // Group: song 1's first slide goes to the end of its last group.
        const QVariantList groups = session->groups();
        const QVariantMap last = groups.constLast().toMap();
        QVERIFY(openOn(0));
        auto *groupMenu = menu->findChild<QObject *>("showSlideMenuGroup");
        QVERIFY(clickCentre(window, submenuItem(menu, groupMenu)));
        QTRY_VERIFY(groupMenu->property("opened").toBool());
        const QString ownGroup = m_services->slidesFor(0).value(0).toMap().value("groupId").toString();
        for (const QVariant &group : groups) {
            const QVariantMap g = group.toMap();
            QCOMPARE(popupItem(groupMenu, "showSlideMenuGroup_" + g.value("label").toString())->property("chosen").toBool(),
                     g.value("id").toString() == ownGroup);
        }
        // Offscreen, a click on a submenu's item doesn't reach the item, as with the header's colors
        // in tst_serviceedits.
        QVERIFY(QMetaObject::invokeMethod(popupItem(groupMenu, "showSlideMenuGroup_" + last.value("label").toString()), "triggered"));
        QTRY_COMPARE(session->selectedKeys(),
                     QStringList{last.value("id").toString() + '/' + last.value("slideCount").toString()});

        // Delete asks first.
        const qsizetype slides = m_services->slidesFor(0).size();
        auto *confirm = window->findChild<QObject *>("showSlideDeleteDialog");
        QVERIFY(openOn(0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuDelete")));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QCOMPARE(m_services->slidesFor(0).size(), slides);
        QMetaObject::invokeMethod(confirm, "accept");
        QVERIFY(session->flush());
        QTRY_VERIFY(m_services->slidesFor(0).size() < slides);

        // Edit Slide opens Edit on the slide.
        QVERIFY(openOn(0));
        const QStringList selected = session->selectedKeys();
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuEdit")));
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QCOMPARE(session->selectedKeys(), selected);
    }

    // ⌘A selects the current item's slides, and then the whole service's (#567). ⌘-click deselects a slide,
    // and the × ends the selection. None of them changes what's live. A plain click still does.
    void commandASelectsTheItemsSlidesThenTheServices()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(selection);
        const auto marked = [&](int itemIndex, int slide) {
            return serviceTile(window, itemIndex, slide)->property("inSelection").toBool();
        };
        const auto selectionText = [&] { return item(window, "selectionText")->property("text").toString(); };
        click(window, serviceTile(window, 1, 0));   // the live item is the current one
        QTRY_COMPARE(m_live->itemIndex(), 1);
        QSignalSpy live(m_live, &LiveState::changed);

        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->keysOf(itemField(1, "songId")).size(), 3);
        QCOMPARE(selection->count(), 3);
        QVERIFY(marked(1, 0) && marked(1, 2) && !marked(0, 0));
        QVERIFY(serviceTile(window, 1, 0)->property("isCurrent").toBool());   // still marked live
        QCOMPARE(selectionText(), QStringLiteral("3 slides selected"));

        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->count(), 12);
        QVERIFY(marked(0, 0) && marked(4, 2));
        QCOMPARE(selectionText(), QStringLiteral("12 slides selected in 4 songs"));

        QVERIFY(commandClick(window, serviceTile(window, 0, 0)));
        QTRY_COMPARE(selection->count(), 11);
        QVERIFY(!marked(0, 0));
        QVERIFY(clickCentre(window, item(window, "clearSelection")));
        QTRY_COMPARE(selection->count(), 0);
        QTRY_VERIFY(!item(window, "selectionBar")->isVisible());
        QCOMPARE(live.count(), 0);

        QVERIFY(pickRow(window, 3));   // the item picked in the sidebar comes before the live one
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->songIds(), QStringList{itemField(3, "songId")});
        QCOMPARE(live.count(), 0);

        click(window, serviceTile(window, 3, 1));
        QTRY_COMPARE(m_live->itemIndex(), 3);
        QCOMPARE(selection->count(), 0);
    }

    // A row of the list and text views also accepts a ⌘-click, on its thumbnail and beside it (#567).
    void commandClickSelectsARowWithoutGoingLive_data() { rowViews(); }
    void commandClickSelectsARowWithoutGoingLive()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        QQuickItem *first = serviceTile(window, 0, 0, row);
        QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, first->mapToScene(QPointF(40, first->height() / 2)).toPoint());
        QTRY_COMPARE(selection->count(), 1);
        QQuickItem *second = serviceTile(window, 0, 1, row);
        QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier,
                          second->mapToScene(QPointF(second->width() - 20, second->height() / 2)).toPoint());
        QTRY_COMPARE(selection->count(), 2);
        QVERIFY(serviceTile(window, 0, 1, row)->property("inSelection").toBool());
        QVERIFY(!m_live->hasSlide());
    }

    // Shift-click selects the slides from the last click to this one and takes nothing live (#579).
    // tst_showselection tests which slides are in a range.
    void shiftClickSelectsTheSlidesInBetween_data()
    {
        rowViews();
        QTest::newRow("grid") << int(ServiceGridSettings::Grid) << QStringLiteral("serviceTile");
    }
    void shiftClickSelectsTheSlidesInBetween()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        click(window, serviceTile(window, 0, 1, row));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QSignalSpy live(m_live, &LiveState::changed);
        QTest::mouseClick(window, Qt::LeftButton, Qt::ShiftModifier, centreOf(*serviceTile(window, 1, 0, row)));
        QTRY_COMPARE(selection->count(), 3);
        QVERIFY(serviceTile(window, 0, 2, row)->property("inSelection").toBool());
        QVERIFY(!serviceTile(window, 0, 0, row)->property("inSelection").toBool());
        QCOMPARE(live.count(), 0);
        QCOMPARE(m_live->itemIndex(), 0);
    }

    void shiftClickSelectsALibrarySongsSlides()
    {
        makeSongs({"One"});
        m_services->showLibrarySong();
        QQuickWindow *window = loadOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(commandClick(window, tile(window, 1)));
        QTRY_COMPARE(selection->count(), 1);
        const auto shiftClickLast = [&] {
            QTest::mouseClick(window, Qt::LeftButton, Qt::ShiftModifier, centreOf(*tile(window, 2)));
        };
        shiftClickLast();
        QTRY_COMPARE(selection->count(), 2);
        QVERIFY(clickCentre(window, item(window, "clearSelection")));   // also forgets where the range started
        QTRY_COMPARE(selection->count(), 0);
        shiftClickLast();
        QTRY_COMPARE(selection->count(), 1);
        QVERIFY(!m_live->hasSlide());
    }

    // With a library song listed, ⌘A selects its slides (#567). Listing another song ends the selection.
    void commandASelectsALibrarySongsSlides()
    {
        const QStringList songs = makeSongs({"One", "Two"});
        m_services->showLibrarySong();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(tile(window, 0));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->keysOf(songs[1]).size(), 3);
        QTRY_VERIFY(tile(window, 0)->property("inSelection").toBool());
        QVERIFY(commandClick(window, tile(window, 0)));
        QTRY_COMPARE(selection->count(), 2);
        QVERIFY(!m_live->hasSlide());

        m_songs->select(songs[0]);
        QTRY_COMPARE(selection->count(), 0);
    }

    // The bar says how many slides aren't song slides, and its text fits the smallest window (#567).
    void theSelectionBarFitsTheSmallestWindow()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Hello"));
        window->resize(window->minimumSize());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QQuickItem *text = item(window, "selectionText");
        QTRY_COMPARE(text->property("text").toString(), QStringLiteral("12 slides selected in 4 songs \u00b7 1 left out"));
        window->grabWindow();   // runs the layouts' polish
        QVERIFY(!text->property("truncated").toBool());
        QQuickItem *clear = item(window, "clearSelection");
        QVERIFY(clear->mapToScene(QPointF(clear->width(), 0)).x() <= window->width());
    }

    // The first click on × ends the selection, and the bar makes room for the slides under it (#567). The
    // second click of a double-click must not take one of those live.
    void aDoubleClickOnTheSelectionsCloseButtonTakesNothingLive_data() { allViews(); }
    void aDoubleClickOnTheSelectionsCloseButtonTakesNothingLive()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        window->resize(window->minimumSize());   // so the service scrolls and one column fills the grid view
        auto *selection = window->findChild<ShowSelection *>();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->count(), 3);
        const QPoint at = centreOf(*item(window, "clearSelection"));

        // Scrolls a slide under ×, below the bar's edge.
        QQuickItem *grid = item(window, "serviceGrid");
        QQuickItem *slide = serviceTile(window, 1, 1, row);
        const qreal centre = slide->mapToScene(QPointF(0, slide->height() / 2)).y();
        grid->setProperty("contentY", grid->property("contentY").toReal() + centre - at.y());
        window->grabWindow();   // runs the layouts' polish

        QTest::mouseDClick(window, Qt::LeftButton, {}, at);
        QTRY_COMPARE(selection->count(), 0);
        window->grabWindow();
        QVERIFY(slide->contains(slide->mapFromScene(at)));   // a slide is there now
        QVERIFY(!m_live->hasSlide());

        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        QTest::mouseClick(window, Qt::LeftButton, {}, at);   // a click of its own still works
        QTRY_VERIFY(m_live->hasSlide());
    }

    // At the end of the service, the slides move down when a click ends the selection and closes the bar
    // (#567). The second click of a double-click must not take the slide above live.
    void aDoubleClickAtTheEndOfTheServiceKeepsItsSlideLive_data() { allViews(); }
    void aDoubleClickAtTheEndOfTheServiceKeepsItsSlideLive()
    {
        QFETCH(int, view);
        QFETCH(QString, row);
        gridSettings()->setView(ServiceGridSettings::View(view));
        QQuickWindow *window = serviceOperatorWindow();
        window->resize(window->minimumSize());   // so the service scrolls and one column fills the grid view
        auto *selection = window->findChild<ShowSelection *>();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->count(), 12);
        QVERIFY(QMetaObject::invokeMethod(item(window, "serviceGrid"), "positionViewAtEnd"));
        window->grabWindow();   // runs the layouts' polish
        QQuickItem *last = serviceTile(window, 4, 2, row);
        const QPoint at = last->mapToScene(QPointF(last->width() / 2, 4)).toPoint();

        QTest::mouseDClick(window, Qt::LeftButton, {}, at);
        QTRY_COMPARE(selection->count(), 0);
        window->grabWindow();
        QVERIFY(!last->contains(last->mapFromScene(at)));   // the slide above is there now
        QCOMPARE(m_live->itemIndex(), 4);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // Only a second click in the same place is ignored (#567). Quick clicks on other slides all count, also
    // right after the bar closes.
    void quickClicksOnOtherSlidesAllCount()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        const auto quickClick = [&](int slide, Qt::KeyboardModifiers modifiers) {
            QQuickItem *tile = serviceTile(window, 0, slide);
            // With a delay, QTest doesn't space the clicks a double-click interval apart.
            QTest::mouseClick(window, Qt::LeftButton, modifiers, centreOf(*tile), 10);
            window->grabWindow();   // runs the layouts' polish, so the next click aims at where a tile is now
        };
        quickClick(0, Qt::ControlModifier);
        quickClick(1, Qt::ControlModifier);
        quickClick(2, Qt::ControlModifier);
        QCOMPARE(selection->count(), 3);
        quickClick(0, Qt::ControlModifier);
        quickClick(1, Qt::ControlModifier);
        quickClick(2, Qt::ControlModifier);   // closes the bar
        QCOMPARE(selection->count(), 0);
        quickClick(0, Qt::ControlModifier);
        QCOMPARE(selection->count(), 1);

        quickClick(0, Qt::ControlModifier);   // closes the bar
        quickClick(1, Qt::NoModifier);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // The menu doesn't show one slide's setting as every slide's (#567). When the slides differ, no theme is
    // checked, the background picker marks none and still offers None, and the transition says it's mixed.
    void theSlideMenuSaysWhenTheSlidesDiffer_data()
    {
        QTest::addColumn<bool>("severalSongs");
        QTest::newRow("one song") << false;
        QTest::newRow("several songs") << true;
    }
    void theSlideMenuSaysWhenTheSlidesDiffer()
    {
        QFETCH(bool, severalSongs);
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *themes = menu->findChild<QObject *>("showSlideMenuThemes");
        const QString lyrics = builtInLyricsTemplateId().toString(QUuid::WithoutBraces);
        const QString song = itemField(0, "songId");
        const QStringList keys = [&] {
            QStringList all;
            for (const QVariant &s : m_services->slidesFor(0))
                all << s.toMap().value("slideKey").toString();
            return all;
        }();
        const QVariantMap first{{song, QStringList{keys[0]}}};
        const auto change = [&](const QVariantMap &slides, const QVariantMap &c) {
            return m_songs->changeSlides(slides, c, m_songs->slidesAsSeen(slides));
        };
        QCOMPARE(change(first, {{"template", lyrics}}), QString());
        QCOMPARE(change(first, {{"transition", QVariantMap{{"kind", "fade"}, {"ms", 700}}}}), QString());
        QCOMPARE(change({{song, QStringList{keys[1]}}}, {{"background", "#112233"}}), QString());   // not the first

        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        if (severalSongs)
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(openSlideMenu(window, 0, 0));
        QVERIFY(clickCentre(window, submenuItem(menu, themes)));
        QTRY_VERIFY(themes->property("opened").toBool());
        QVERIFY(!popupItem(themes, "showSlideMenuThemeOwn")->property("chosen").toBool());
        QVERIFY(!popupItem(themes, "showSlideMenuTheme_" + lyrics)->property("chosen").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        auto *picker = window->findChild<QObject *>("showSlideMenuBackgroundPicker");
        QVERIFY(openSlideMenu(window, 0, 0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuMedia")));
        QTRY_VERIFY(picker->property("opened").toBool());
        QCOMPARE(picker->property("currentId").toString(), QString());
        QVERIFY(picker->property("mixed").toBool());
        QVERIFY(picker->findChild<QQuickItem *>("noBackground")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(picker, "close"));
        QTRY_VERIFY(!picker->property("visible").toBool());

        QVERIFY(openSlideMenu(window, 0, 0));
        QCOMPARE(popupItem(menu, "showSlideMenuDisable")->property("text").toString(), QStringLiteral("Disable"));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuTransitions")));
        auto *dialog = window->findChild<QObject *>("showSlideTransitionDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *controls = window->findChild<QObject *>("showSlideMenuTransitionControls");
        QVERIFY(controls->property("mixed").toBool());
        if (severalSongs) {
            // Only the kind is chosen, so the slides still keep their own lengths.
            QVERIFY(QMetaObject::invokeMethod(controls, "edited", Q_ARG(QVariant, (QVariantMap{{"kind", "dip"}}))));
            QVERIFY(controls->property("mixed").toBool());
            // A cut has no length, so choosing it settles the transition.
            QVERIFY(QMetaObject::invokeMethod(controls, "edited", Q_ARG(QVariant, (QVariantMap{{"kind", "cut"}}))));
            QVERIFY(!controls->property("mixed").toBool());
            QVERIFY(QMetaObject::invokeMethod(controls, "edited", Q_ARG(QVariant, (QVariantMap{{"kind", "dip"}}))));
            QVERIFY(QMetaObject::invokeMethod(controls, "edited", Q_ARG(QVariant, (QVariantMap{{"ms", 500}}))));
            QVERIFY(!controls->property("mixed").toBool());
        }
    }

    // The slide menu's Label submenu (#405) sets the label, and the slide's tile shows it. The submenu is
    // enabled for the live slide, and the screen doesn't change. Edit labels… opens Settings.
    void theSlideMenuLabelsASlide()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *labelMenu = window->findChild<QObject *>("showSlideMenuLabel");
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *labels = m_engine->singletonInstance<SlideLabels *>("Visualis.Ui", "SlideLabels");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && labelMenu && settings && labels && session);
        const QString repeat = labels->labels()[2].id.toString(QUuid::WithoutBraces);
        const auto chip = [&] { return findItem(serviceTile(window, 0, 1), "slideLabelChip"); };
        const auto openLabels = [&](int item, int slide) {
            return openSlideMenu(window, item, slide) && clickCentre(window, submenuItem(menu, labelMenu))
                   && QTest::qWaitFor([&] { return labelMenu->property("opened").toBool(); });
        };
        const auto pick = [&](const QString &entry) {
            QQuickItem *item = popupItem(labelMenu, entry);
            return item && QMetaObject::invokeMethod(item, "triggered") && QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([&] { return !menu->property("visible").toBool(); });
        };
        QVERIFY(!chip()->isVisible());
        click(window, serviceTile(window, 0, 1));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        const Content content = m_live->content();

        QVERIFY(openLabels(0, 1));
        QVERIFY(popupItem(labelMenu, "slideLabelNone")->property("chosen").toBool());
        QVERIFY(pick("slideLabel_" + repeat));
        QVERIFY(session->flush());
        QTRY_VERIFY(chip()->isVisible());
        QCOMPARE(chip()->property("name").toString(), "Repeat");
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->content(), content);

        // The tile shows a rename or a new color from Settings at once. For a deleted label, the tile shows
        // the name that the slide stored, and the menu still lists that name, checked.
        QVERIFY(labels->setName(repeat, "Again"));
        QVERIFY(labels->setColor(repeat, "#ffee88"));
        QCOMPARE(chip()->property("name").toString(), "Again");
        QCOMPARE(chip()->property("color").value<QColor>(), QColor("#ffee88"));
        QVERIFY(labels->remove(repeat));
        QCOMPARE(chip()->property("name").toString(), "Repeat");
        QVERIFY(openLabels(0, 1));
        QVERIFY(popupItem(labelMenu, "slideLabel_" + repeat)->property("chosen").toBool());
        QVERIFY(pick("slideLabelNone"));
        QTRY_VERIFY(!chip()->isVisible());

        QVERIFY(openLabels(0, 1));
        QVERIFY(pick("slideLabelEdit"));
        QTRY_VERIFY(settings->isVisible());
        QTRY_VERIFY(findItem(settings->contentItem(), "slideLabelsPane")->isVisible());
        settings->close();

        // Only song slides can have a label. Any other slide opens its item's menu, which has no labels (#570).
        QVERIFY(m_services->addMedia(m_services->openId(), importStill("Dawn.png", Qt::darkGreen), "Dawn", 5));
        QTRY_VERIFY(serviceTile(window, 5, 0));
        QVERIFY(clickCentre(window, serviceTile(window, 5, 0), Qt::RightButton));
        QTRY_VERIFY(window->findChild<QObject *>("slideItemMenu")->property("opened").toBool());
        QVERIFY(!menu->property("visible").toBool());
    }

    // After a confirmation question, one label is set on the selected slides of several songs (#405).
    void theSlideMenuLabelsSlidesOfSeveralSongs()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *labelMenu = window->findChild<QObject *>("showSlideMenuLabel");
        auto *ask = window->findChild<QObject *>("showSlidesChangeDialog");
        const QString repeat = builtInSlideLabels()[2].id.toString(QUuid::WithoutBraces);
        const auto labelled = [&](int item) {
            int count = 0;
            for (const QVariant &s : m_services->slidesFor(item))
                count += s.toMap()["label"].toMap()["id"] == repeat;
            return count;
        };
        const QVariantMap first{{itemField(0, "songId"), QStringList{m_services->slidesFor(0)[0].toMap()["slideKey"].toString()}}};
        QCOMPARE(m_songs->changeSlides(first, {{"label", QVariantMap{{"id", repeat}, {"name", "Repeat"}}}},
                                       m_songs->slidesAsSeen(first)), QString());
        QCOMPARE(labelled(0), 1);

        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(openSlideMenu(window, 0, 0));
        QVERIFY(labelMenu->property("mixed").toBool());
        QCOMPARE(labelMenu->property("title").toString(), "Label (mixed)");
        QVERIFY(clickCentre(window, submenuItem(menu, labelMenu)));
        QTRY_VERIFY(labelMenu->property("opened").toBool());
        QVERIFY(!popupItem(labelMenu, "slideLabel_" + repeat)->property("chosen").toBool());
        QVERIFY(QMetaObject::invokeMethod(popupItem(labelMenu, "slideLabel_" + repeat), "triggered"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(ask->property("opened").toBool());
        QCOMPARE(labelled(1), 0);
        QVERIFY(QMetaObject::invokeMethod(ask, "accept"));
        for (int item : {0, 1, 3, 4})
            QTRY_COMPARE(labelled(item), int(m_services->slidesFor(item).size()));
    }

    // Leaving Show ends the selection, so no old selection remains when the operator returns (#567).
    void leavingShowEndsTheSelection()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->count(), 3);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "edit")));
        QTRY_COMPARE(selection->count(), 0);
    }

    // The slide menu changes every slide of one selected item, as one undo step in Edit (#567). The items
    // that act on one slide are disabled.
    void theSlideMenuChangesAnItemsSelectedSlides()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        auto *selection = window->findChild<ShowSelection *>();
        click(window, serviceTile(window, 0, 1));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        const QString liveKey = m_live->slideKey();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(openSlideMenu(window, 0, 0));
        QCOMPARE(popupItem(menu, "showSlideMenuCount")->property("text").toString(), QStringLiteral("3 slides"));
        for (const char *off : {"showSlideMenuQuickEdit", "showSlideMenuEdit", "showSlideMenuHotKey", "showSlideMenuCopyStyle",
                                "showSlideMenuCut", "showSlideMenuCopy", "showSlideMenuPaste", "showSlideMenuDelete"})
            QVERIFY2(!popupItem(menu, off)->isEnabled(), off);
        QVERIFY(!menu->findChild<QObject *>("showSlideMenuGroup")->property("enabled").toBool());
        QVERIFY(popupItem(menu, "showSlideMenuTransitions")->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuMedia")->isEnabled());
        QVERIFY(!popupItem(menu, "showSlideMenuDisable")->isEnabled());   // the live slide is one of them

        const QString lyrics = builtInLyricsTemplateId().toString(QUuid::WithoutBraces);
        QVERIFY(pickTheme(window, lyrics));
        QVERIFY(session->flush());
        const QUuid song = QUuid::fromString(itemField(0, "songId"));
        QCOMPARE(themedSlides(song), 3);
        QCOMPARE(m_live->slideKey(), liveKey);
        QVERIFY(!m_live->textCleared());
        QCOMPARE(selection->count(), 3);   // for another change
        session->undo();
        QVERIFY(session->flush());
        QCOMPARE(themedSlides(song), 0);
        QVERIFY(!session->canUndo());

        // Once another item is live, Disable works.
        m_services->goLive(1, 0);
        QVERIFY(openSlideMenu(window, 0, 0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuDisable")));
        QVERIFY(session->flush());
        QTRY_COMPARE(m_services->slidesFor(0).value(2).toMap().value("liveIndex").toInt(), -1);
        QTRY_VERIFY(!menu->property("visible").toBool());

        // A right-click on a slide outside the selection opens the menu for that slide alone.
        const int selected = selection->count();
        QVERIFY(selected > 1);
        QVERIFY(openSlideMenu(window, 1, 1));
        QCOMPARE(selection->count(), selected);
        QCOMPARE(session->selectedKeys().size(), 1);
        QVERIFY(popupItem(menu, "showSlideMenuQuickEdit")->isEnabled());
    }

    // The outline goes with the menu, and a right-click outside a selection leaves the selection highlighted.
    // So a dialog's title says which slides it's for (#570).
    void theSlideMenusDialogsNameTheirSlides()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(menu && selection);
        const auto title = [&](int item, const char *entry, const char *dialogName) {
            auto *dialog = window->findChild<QObject *>(dialogName);
            if (!dialog || !openSlideMenu(window, item, 0) || !clickCentre(window, popupItem(menu, entry))
                || !QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); }))
                return QStringLiteral("didn't open");
            const QString text = dialog->property("title").toString();
            QMetaObject::invokeMethod(dialog, "close");
            return QTest::qWaitFor([dialog] { return !dialog->property("visible").toBool(); })
                       ? text : QStringLiteral("didn't close");
        };
        const auto transition = [&](int item) { return title(item, "showSlideMenuTransitions", "showSlideTransitionDialog"); };
        const auto background = [&](int item) { return title(item, "showSlideMenuMedia", "showSlideMenuBackgroundPicker"); };

        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->count(), 3);
        QCOMPARE(transition(1), QStringLiteral("Transition of \"Amazing grace how sweet the sound\""));
        QCOMPARE(background(1), QStringLiteral("Background of \"Amazing grace how sweet the sound\""));
        QCOMPARE(title(1, "showSlideMenuHotKey", "showSlideHotKeyDialog"),
                 QStringLiteral("Hot key for \"Amazing grace how sweet the sound\""));
        QCOMPARE(selection->count(), 3);
        QCOMPARE(transition(0), QStringLiteral("Transition of 3 slides"));
        QCOMPARE(background(0), QStringLiteral("Background of 3 slides"));

        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(selection->count(), 12);
        QCOMPARE(background(0), QStringLiteral("Background of 12 slides in 4 songs"));
    }

    // A change to several songs asks first, because it can't be undone (#567). Cancel changes nothing.
    void theSlideMenuAsksBeforeChangingSeveralSongs()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *ask = window->findChild<QObject *>("showSlidesChangeDialog");
        QVERIFY(ask);
        click(window, serviceTile(window, 0, 1));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        const QString liveKey = m_live->slideKey();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        const auto themed = [&] {
            int slides = 0;
            for (int i : {0, 1, 3, 4})
                slides += themedSlides(QUuid::fromString(itemField(i, "songId")));
            return slides;
        };
        const QString lyrics = builtInLyricsTemplateId().toString(QUuid::WithoutBraces);

        QVERIFY(openSlideMenu(window, 0, 0));
        QCOMPARE(popupItem(menu, "showSlideMenuCount")->property("text").toString(), QStringLiteral("12 slides in 4 songs"));
        QVERIFY(!popupItem(menu, "showSlideMenuPasteStyle")->isEnabled());
        QVERIFY(pickTheme(window, lyrics));
        QTRY_VERIFY(ask->property("opened").toBool());
        QCOMPARE(ask->property("title").toString(), QStringLiteral("Change the theme of 12 slides in 4 songs?"));
        QVERIFY(QMetaObject::invokeMethod(ask, "reject"));
        QTRY_VERIFY(!ask->property("visible").toBool());
        QCOMPARE(themed(), 0);

        QVERIFY(openSlideMenu(window, 0, 0));
        QVERIFY(pickTheme(window, lyrics));
        QTRY_VERIFY(ask->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(ask, "accept"));
        QTRY_COMPARE(themed(), 12);
        QTRY_VERIFY(!ask->property("visible").toBool());
        QCOMPARE(m_live->slideKey(), liveKey);
        QVERIFY(!m_live->textCleared());

        // The transition's edits are saved only after Done and then a yes to the question.
        auto *transition = window->findChild<QObject *>("showSlideTransitionDialog");
        const auto faded = [&] {
            const Song song = *m_songs->loadSong(QUuid::fromString(itemField(4, "songId")));
            return overrides::overridesTransition(song.groups[0].slideOverride(0));
        };
        QVERIFY(openSlideMenu(window, 0, 0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuTransitions")));
        QTRY_VERIFY(transition->property("opened").toBool());
        QObject *controls = window->findChild<QObject *>("showSlideMenuTransitionControls");
        QVERIFY(QMetaObject::invokeMethod(controls, "edited", Q_ARG(QVariant, (QVariantMap{{"kind", "fade"}}))));
        QVERIFY(QMetaObject::invokeMethod(controls, "edited", Q_ARG(QVariant, (QVariantMap{{"ms", 600}}))));
        QVERIFY(!faded());
        QVERIFY(clickCentre(window, window->findChild<QQuickItem *>("showSlideTransitionDone")));
        QTRY_VERIFY(ask->property("opened").toBool());
        QCOMPARE(ask->property("title").toString(), QStringLiteral("Change the transition of 12 slides in 4 songs?"));
        QVERIFY(QMetaObject::invokeMethod(ask, "accept"));
        QTRY_VERIFY(faded());
        QTRY_VERIFY(!ask->property("visible").toBool());
    }

    // A slide can go live while the question is open, for example from MIDI. Then it isn't disabled (#567).
    void aSlideThatGoesLiveBeforeTheAnswerIsntDisabled()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *ask = window->findChild<QObject *>("showSlidesChangeDialog");
        auto *refused = window->findChild<QObject *>("showSlideRefusedDialog");
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(openSlideMenu(window, 0, 0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuDisable")));
        QTRY_VERIFY(ask->property("opened").toBool());
        QCOMPARE(ask->property("title").toString(), QStringLiteral("Disable 12 slides in 4 songs?"));
        QVERIFY(m_services->goLive(1, 0));
        QVERIFY(QMetaObject::invokeMethod(ask, "accept"));
        QTRY_VERIFY(refused->property("opened").toBool());
        QCOMPARE(m_services->slidesFor(1).value(0).toMap().value("liveIndex").toInt(), 0);
        QVERIFY(m_live->hasSlide());
    }

    // The slide menu's Copy, Paste and Cut use the session's slide clipboard (#530). Cut asks for
    // confirmation first, as Delete does. The C++ cases are in tst_songeditor.
    void theSlideClipboardItemsReachTheirActions()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        auto *confirm = window->findChild<QObject *>("showSlideCutDialog");
        QVERIFY(menu && session && confirm);
        const auto openOn = [&](int slide) {
            return clickCentre(window, serviceTile(window, 0, slide), Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
        };
        const qsizetype slides = m_services->slidesFor(0).size();

        QVERIFY(openOn(0));
        QVERIFY(!popupItem(menu, "showSlideMenuPaste")->isEnabled());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuCopy")));
        QTRY_VERIFY(session->hasCopiedSlide());

        QVERIFY(openOn(0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuPaste")));
        QTRY_COMPARE(m_services->slidesFor(0).size(), slides + 1);

        QVERIFY(openOn(1));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuCut")));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QCOMPARE(m_services->slidesFor(0).size(), slides + 1);
        QMetaObject::invokeMethod(confirm, "accept");
        QTRY_COMPARE(m_services->slidesFor(0).size(), slides);
    }

    // Hot Key… sets the slide's hot key (#532), and the key then takes the slide live. Remove Key
    // takes it away. The C++ cases are in tst_inputmappings and tst_livestate.
    void theHotKeyItemSetsAKeyThatTakesTheSlideLive()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *dialog = window->findChild<QObject *>("showSlideHotKeyDialog");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(menu && dialog && mappings);
        const QVariantMap slide = m_services->slidesFor(0).value(1).toMap();
        const QString songId = slide.value("songId").toString();
        const QString key = slide.value("slideKey").toString();
        QVERIFY(!key.isEmpty());

        QVERIFY(clickCentre(window, serviceTile(window, 0, 1), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuHotKey")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(dialog, "slideHotKeyCapture")));
        QTest::keyClick(window, Qt::Key_1);
        QTRY_COMPARE(mappings->slideHotKey(songId, key), QStringLiteral("1"));
        QMetaObject::invokeMethod(dialog, "close");
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // From another item of the service.
        QVERIFY(clickCentre(window, serviceTile(window, 1, 0)));
        QTRY_COMPARE(m_live->itemIndex(), 1);
        QTest::keyClick(window, Qt::Key_1);
        QTRY_COMPARE(m_live->slideKey(), key);
        QCOMPARE(m_live->itemIndex(), 0);

        QVERIFY(clickCentre(window, serviceTile(window, 0, 1), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuHotKey")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *dialogFooter = dialog->property("footer").value<QQuickItem *>();
        QVERIFY(dialogFooter);
        QVERIFY(clickCentre(window, findItem(dialogFooter, "slideHotKeyRemove")));
        QTRY_COMPARE(mappings->slideHotKey(songId, key), QString());
    }

    // A Paste the library refuses says why in a dialog (#530).
    void aRefusedPasteSaysWhy()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *refused = window->findChild<QObject *>("showSlideRefusedDialog");
        QVERIFY(menu && refused);
        const auto openOn = [&](int slide) {
            return clickCentre(window, serviceTile(window, 0, slide), Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
        };
        QVERIFY(openOn(0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuCopy")));
        QTRY_VERIFY(!menu->property("visible").toBool());
        const qsizetype slides = m_services->slidesFor(0).size();

        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        QVERIFY(openOn(0));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuPaste")));
        QTRY_VERIFY(refused->property("opened").toBool());
        QCOMPARE(refused->property("title").toString(), QStringLiteral("Couldn't paste the slide"));
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        QCOMPARE(m_services->slidesFor(0).size(), slides);
    }

    // Quick Edit opens a text box over the tile (#530). The box holds the slide's text and has the
    // focus. Done saves the text through the session, and Escape discards the typing.
    void quickEditChangesTheSlidesTextOverItsTile()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *editor = window->findChild<QObject *>("showSlideQuickEdit");
        QVERIFY(menu && editor);
        const QVariantMap slide = m_services->slidesFor(0).value(0).toMap();
        QQuickItem *tile = serviceTile(window, 0, 0);
        const auto quickEdit = [&] {
            return clickCentre(window, tile, Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); })
                   && clickCentre(window, popupItem(menu, "showSlideMenuQuickEdit"))
                   && QTest::qWaitFor([editor] { return editor->property("opened").toBool(); });
        };

        QVERIFY(quickEdit());
        auto *text = popupItem(editor, "showSlideQuickEditText");
        QVERIFY(text);
        QTRY_VERIFY(text->hasActiveFocus());
        QCOMPARE(text->property("text").toString(), slide.value("text").toString());
        const QPointF tileAt = tile->mapToScene({0, 0});
        auto *box = editor->property("contentItem").value<QQuickItem *>()->parentItem();
        QVERIFY(box->mapRectToScene(box->boundingRect()).contains(tileAt + QPointF(1, 1)));

        // Escape discards the typing.
        text->setProperty("text", "Not kept");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());
        QCOMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(), slide.value("text").toString());

        QVERIFY(quickEdit());
        QCOMPARE(text->property("text").toString(), slide.value("text").toString());
        text->setProperty("text", "Quick line one\nQuick line two");
        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditDone")));
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_COMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(),
                     QStringLiteral("Quick line one\nQuick line two"));

        // Cancel discards the typing.
        QVERIFY(quickEdit());
        text->setProperty("text", "Not kept either");
        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditCancel")));
        QTRY_VERIFY(!editor->property("visible").toBool());
        QCOMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(),
                 QStringLiteral("Quick line one\nQuick line two"));

        // Command-Return saves.
        QVERIFY(quickEdit());
        QTRY_VERIFY(text->hasActiveFocus());
        text->setProperty("text", "Saved by key");
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_COMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(), QStringLiteral("Saved by key"));
    }

    // While the library is busy, Quick Edit's Done keeps the box open and says the text isn't saved
    // yet (#530). The session saves it once the library is free, and the box then closes.
    void quickEditSaysWhenTheLibraryIsBusy()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *editor = window->findChild<QObject *>("showSlideQuickEdit");
        QVERIFY(menu && editor);
        QVERIFY(clickCentre(window, serviceTile(window, 0, 0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuQuickEdit")));
        QTRY_VERIFY(editor->property("opened").toBool());

        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        popupItem(editor, "showSlideQuickEditText")->setProperty("text", "Typed while busy");
        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditDone")));
        QVERIFY(editor->property("visible").toBool());
        QVERIFY(editor->property("failure").toString().startsWith("Not saved yet"));
        QTest::qWait(400);   // a few retries, which keep the note that the box closes once it's saved
        QVERIFY(editor->property("failure").toString().contains("closes then"));
        QVERIFY(other.releaseLock());
        QTRY_COMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(), QStringLiteral("Typed while busy"));
        QTRY_VERIFY(!editor->property("visible").toBool());

        // Typing after a busy Done keeps the box open once the first text saves, so it isn't lost.
        QVERIFY(clickCentre(window, serviceTile(window, 0, 0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuQuickEdit")));
        QTRY_VERIFY(editor->property("opened").toBool());
        QVERIFY(other.holdWriteLock());
        auto *text = popupItem(editor, "showSlideQuickEditText");
        text->setProperty("text", "First fix");
        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditDone")));
        QVERIFY(editor->property("failure").toString().startsWith("Not saved yet"));
        text->setProperty("text", "Second fix");
        QVERIFY(other.releaseLock());
        QTRY_COMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(), QStringLiteral("First fix"));
        QTRY_COMPARE(editor->property("failure").toString(), QString());
        QVERIFY(editor->property("visible").toBool());
        QCOMPARE(text->property("text").toString(), QStringLiteral("Second fix"));
        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditDone")));
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_COMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(), QStringLiteral("Second fix"));
    }

    // If the slide changes while Quick Edit is open, as a restore can change it, Done doesn't write the
    // typing over it (#530). The box stays open and says why.
    void quickEditDoesntOverwriteASlideThatChanged()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *editor = window->findChild<QObject *>("showSlideQuickEdit");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && editor && session);
        const QString key = m_services->slidesFor(0).value(0).toMap().value("slideKey").toString();
        QVERIFY(clickCentre(window, serviceTile(window, 0, 0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuQuickEdit")));
        QTRY_VERIFY(editor->property("opened").toBool());

        QVERIFY(session->setSlideText(key, "Changed elsewhere"));
        popupItem(editor, "showSlideQuickEditText")->setProperty("text", "Typed over it");
        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditDone")));
        QVERIFY(editor->property("visible").toBool());
        QVERIFY(editor->property("failure").toString().contains("changed"));
        QCOMPARE(session->slideText(key), QStringLiteral("Changed elsewhere"));
    }

    // Done with the text unchanged closes the box without saving, even while the session still shows
    // an earlier error (#530).
    void quickEditsDoneWithNoChangeJustCloses()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *editor = window->findChild<QObject *>("showSlideQuickEdit");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && editor && session);
        QVERIFY(clickCentre(window, serviceTile(window, 0, 0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuQuickEdit")));
        QTRY_VERIFY(editor->property("opened").toBool());

        // A refused edit leaves its error in the session.
        const QString key = m_services->slidesFor(0).value(0).toMap().value("slideKey").toString();
        QVERIFY(session->copySlide(key));
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        QCOMPARE(session->pasteSlide(key), QString());
        QVERIFY(q.exec("DROP TRIGGER refuse"));
        QVERIFY(!session->error().isEmpty());

        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditDone")));
        QTRY_VERIFY(!editor->property("visible").toBool());
    }

    // Quitting saves Quick Edit's typing (#530): Main calls each view's commitPending on close, and Show's
    // reaches the open box, so the text isn't lost without a word.
    void quittingSavesQuickEditsTyping()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *editor = window->findChild<QObject *>("showSlideQuickEdit");
        auto *view = window->findChild<QObject *>("showView");
        QVERIFY(menu && editor && view);
        QVERIFY(clickCentre(window, serviceTile(window, 0, 0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuQuickEdit")));
        QTRY_VERIFY(editor->property("opened").toBool());

        popupItem(editor, "showSlideQuickEditText")->setProperty("text", "Typed before quitting");
        QVERIFY(QMetaObject::invokeMethod(view, "commitPending"));
        QTRY_COMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(),
                     QStringLiteral("Typed before quitting"));
    }

    // When Edit opens another song while Quick Edit is open, Done doesn't save the text into that song.
    // The box stays open and shows a message saying why (#530).
    void quickEditDoesntSaveIntoAnotherSong()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *editor = window->findChild<QObject *>("showSlideQuickEdit");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && editor && session);
        const QVariantMap slide = m_services->slidesFor(0).value(0).toMap();
        QVERIFY(clickCentre(window, serviceTile(window, 0, 0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuQuickEdit")));
        QTRY_VERIFY(editor->property("opened").toBool());

        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nOther line"));
        const QString other = m_songs->selectedId();
        const Song stored = *m_songs->loadSong(QUuid::fromString(other));
        QVERIFY(session->selectSlidesOf(other, {visualis::slideKey(stored.groups[0].id, 0)}));
        popupItem(editor, "showSlideQuickEditText")->setProperty("text", "Not for this song");
        QVERIFY(clickCentre(window, popupItem(editor, "showSlideQuickEditDone")));
        QVERIFY(editor->property("visible").toBool());
        QVERIFY(editor->property("failure").toString().contains("closed"));
        QCOMPARE(*m_songs->loadSong(QUuid::fromString(other)), stored);
        QCOMPARE(m_services->slidesFor(0).value(0).toMap().value("text").toString(), slide.value("text").toString());
    }

    // The slide on air can't be disabled or deleted from the menu, nor moved to another group, and
    // neither can an earlier slide of its group, whose removal renumbers it (#514). Which slide is on
    // air is LiveState's call (tst_livestate); this is the smoke test that the menu follows it.
    // Every other slide's menu, and the live slide's other items, work as before. Disable and Delete
    // say why in a tooltip, as Add Media does. Group is a submenu, which has no tooltip. Cut is
    // enabled only when Delete is. Paste is disabled after an earlier slide of the live slide's group,
    // because the paste would renumber the live slide (#530).
    void theLiveSlidesMenuKeepsItOnScreen()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *groupMenu = window->findChild<QObject *>("showSlideMenuGroup");
        QVERIFY(menu && groupMenu);
        const auto openOn = [&](int slide) {
            const bool opened = clickCentre(window, serviceTile(window, 0, slide), Qt::RightButton)
                                && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
            return opened;
        };
        const auto close = [&] {
            QMetaObject::invokeMethod(menu, "close");
            return QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
        };
        const auto tipOf = [&](const char *name) {
            QQuickItem *item = popupItem(menu, name);
            QTest::mouseMove(window, centreOf(*item));
            auto *tip = item->findChild<QObject *>("menuItemToolTip");
            return tip && QTest::qWaitFor([tip] { return tip->property("visible").toBool(); })
                       ? tip->property("text").toString() : QString();
        };

        // Verse 1's second slide is on air.
        auto *session = window->findChild<SongEditor *>();
        const QVariantMap copied = m_services->slidesFor(0).value(2).toMap();
        QVERIFY(session->selectSlidesOf(copied.value("songId").toString(), {copied.value("slideKey").toString()}));
        QVERIFY(session->copySlide(copied.value("slideKey").toString()));
        QVERIFY(m_services->goLive(0, 1));
        QVERIFY(openOn(1));
        QVERIFY(!popupItem(menu, "showSlideMenuDisable")->isEnabled());
        QVERIFY(!popupItem(menu, "showSlideMenuDelete")->isEnabled());
        QVERIFY(!popupItem(menu, "showSlideMenuCut")->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuPaste")->isEnabled());   // after it: it keeps its number
        QVERIFY(popupItem(menu, "showSlideMenuQuickEdit")->isEnabled());
        QVERIFY(!submenuItem(menu, groupMenu)->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuEdit")->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuTransitions")->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuCopyStyle")->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuMedia")->isEnabled());
        QCOMPARE(tipOf("showSlideMenuDisable"), QStringLiteral("This slide is live now."));
        QVERIFY(close());

        // The slide before it in the group: disabling leaves the live one alone, deleting renumbers it.
        QVERIFY(openOn(0));
        QVERIFY(popupItem(menu, "showSlideMenuDisable")->isEnabled());
        QVERIFY(!popupItem(menu, "showSlideMenuDelete")->isEnabled());
        QVERIFY(!popupItem(menu, "showSlideMenuCut")->isEnabled());
        QVERIFY(!popupItem(menu, "showSlideMenuPaste")->isEnabled());
        QVERIFY(!submenuItem(menu, groupMenu)->isEnabled());
        QVERIFY(tipOf("showSlideMenuDelete").contains("would change"));
        QVERIFY(tipOf("showSlideMenuCut").contains("would change"));
        QVERIFY(tipOf("showSlideMenuPaste").contains("would change"));
        QVERIFY(close());

        // The menu follows the live slide while it's open and after it moves on.
        QVERIFY(m_services->goLive(0, 2));
        QVERIFY(openOn(0));
        QVERIFY(popupItem(menu, "showSlideMenuDisable")->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuDelete")->isEnabled());
        QVERIFY(submenuItem(menu, groupMenu)->isEnabled());
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(!popupItem(menu, "showSlideMenuDisable")->isEnabled());
        QVERIFY(close());
    }

    // In the list view, right-clicking a row opens the menu on its slide (#514).
    void aListRowsMenuIsForItsSlide()
    {
        gridSettings()->setView(ServiceGridSettings::List);
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        QVERIFY(menu);
        const QString key = m_services->slidesFor(0).value(0).toMap().value("slideKey").toString();
        QQuickItem *row = serviceTile(window, 0, 0, "serviceListRow");
        QVERIFY(row);
        QVERIFY(clickCentre(window, row, Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        auto *session = window->findChild<SongEditor *>();
        QCOMPARE(session->selectedKeys(), QStringList{key});
        QVERIFY(popupItem(menu, "showSlideMenuDisable")->isEnabled());
        QMetaObject::invokeMethod(menu, "close");
        QTRY_VERIFY(!menu->property("visible").toBool());

        // Right-clicking the row's thumbnail opens the menu too.
        const QString secondKey = m_services->slidesFor(0).value(1).toMap().value("slideKey").toString();
        QVERIFY(clickCentre(window, findItem(serviceTile(window, 0, 1, "serviceListRow"), "serviceListTile"), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(session->selectedKeys(), QStringList{secondKey});
    }

    // Once the preflight finds a media item's file missing, the item's tile marks it Missing (#407).
    void aTileMarksMissingMedia()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const QString still = importStill("Countdown.png", Qt::red);
        QVERIFY(m_services->addMedia(m_services->openId(), still, "Countdown", 5));
        QTRY_VERIFY(!m_services->preflightChecking());
        QQuickItem *marker = findItem(serviceTile(window, 5, 0), "backgroundTrouble");
        QVERIFY(marker);
        QVERIFY(!marker->isVisible());

        QVERIFY(QFile::remove(checkMedia(media()->snapshot(), QUuid::fromString(still)).path));
        QVERIFY(m_services->runPreflight(m_services->openId()));
        QTRY_VERIFY(findItem(serviceTile(window, 5, 0), "backgroundTrouble")->isVisible());
        QCOMPARE(findItem(serviceTile(window, 5, 0), "backgroundTrouble")->property("text").toString(),
                 QStringLiteral("Missing"));
    }

    // A video's tile shows the video's length (#407). While the video is the background on screen,
    // the tile also shows whether the video is playing or paused.
    void aVideoTileShowsItsLengthAndWhetherItPlays()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const QString clip = importFile(QStringLiteral(FIXTURES_DIR "/media/h264-320x180-30fps-2s.mp4"));
        QVERIFY(m_services->addMedia(m_services->openId(), clip, "Clip", 5));
        QQuickItem *badge = findItem(serviceTile(window, 5, 0), "mediaBadge");
        QVERIFY(badge);
        QVERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("0:02"));

        QVERIFY(m_services->goLive(5));
        QTRY_COMPARE(badge->property("text").toString(), QStringLiteral("Playing · 0:02"));
        QCOMPARE(badge->property("tone").toString(), QStringLiteral("live"));
        m_live->goToBlack();   // it plays on under the cover (#577)
        QCOMPARE(badge->property("tone").toString(), QStringLiteral("neutral"));
        QCOMPARE(badge->property("text").toString(), QStringLiteral("Playing · 0:02"));
        m_live->goToBlack();
        QVERIFY(m_live->toggleBackgroundPaused());
        QTRY_COMPARE(badge->property("text").toString(), QStringLiteral("Paused · 0:02"));
        m_live->clearBackground();
        QTRY_COMPARE(badge->property("text").toString(), QStringLiteral("0:02"));
    }

    // A library song's selectedSlides carry songId/slideKey/groupId and keep disabled slides dimmed
    // so Show mode's right-click slide menu works on library tiles too (#534).
    void librarySongSelectedSlidesCarryKeysAndIncludeDisabled()
    {
        QVERIFY(m_songs->createFromPaste("Grace", "Verse 1\nLine 1\n\nLine 2\n\nChorus\nPraise\n"));
        const QString id = m_songs->selectedId();
        std::optional<Song> song = m_songs->loadSong(QUuid::fromString(id));
        QVERIFY(song);
        QCOMPARE(song->groups.size(), 2);
        QCOMPARE(song->groups[0].slides.size(), 2);
        // Disable slide 1 of Verse 1 and add an empty group (synthetic blank slide).
        overrides::setSlideEnabled(song->groups[0].slideOverrides[1], false);
        Group emptyGroup;
        emptyGroup.id = QUuid::createUuid();
        emptyGroup.label = QStringLiteral("Intro");
        song->groups.append(emptyGroup);
        QVERIFY(m_songs->saveSong(*song).ok);

        const QVariantList slides = m_songs->selectedSlides();
        QCOMPARE(slides.size(), 4);

        const auto map = [&](int i) { return slides[i].toMap(); };
        QCOMPARE(map(0).value("songId").toString(), id);
        QCOMPARE(map(0).value("slideKey").toString(), slideKey(song->groups[0].id, 0));
        QCOMPARE(map(0).value("groupId").toString(), song->groups[0].id.toString(QUuid::WithoutBraces));
        QCOMPARE(map(0).value("liveIndex").toInt(), 0);

        QCOMPARE(map(1).value("songId").toString(), id);
        QCOMPARE(map(1).value("slideKey").toString(), slideKey(song->groups[0].id, 1));
        QCOMPARE(map(1).value("groupId").toString(), song->groups[0].id.toString(QUuid::WithoutBraces));
        QCOMPARE(map(1).value("liveIndex").toInt(), -1);

        QCOMPARE(map(2).value("songId").toString(), id);
        QCOMPARE(map(2).value("slideKey").toString(), slideKey(song->groups[1].id, 0));
        QCOMPARE(map(2).value("groupId").toString(), song->groups[1].id.toString(QUuid::WithoutBraces));
        QCOMPARE(map(2).value("liveIndex").toInt(), 1);

        // Synthetic blank slide for a group with no slides isn't editable.
        QCOMPARE(map(3).value("songId").toString(), QString());
        QCOMPARE(map(3).value("slideKey").toString(), QString());
        QCOMPARE(map(3).value("groupId").toString(), QString());
    }

    // A slide's key is its place in its group, so after the slide is cut, the key refers to the next
    // slide (#557).
    void cuttingThePickedSlideLeavesTheDeleteKeyNothing()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *cutDialog = window->findChild<QObject *>("showSlideCutDialog");
        auto *deleteDialog = window->findChild<QObject *>("showSlideDeleteDialog");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && cutDialog && deleteDialog && session);
        const auto pickWithMenu = [&](int itemIndex) {
            return clickCentre(window, serviceTile(window, itemIndex, 0), Qt::RightButton)
                   && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
        };
        const auto closeMenu = [&] {
            return QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
        };
        const qsizetype slides = m_services->slidesFor(0).size();
        QVERIFY(pickWithMenu(0));
        QVERIFY(QMetaObject::invokeMethod(popupItem(menu, "showSlideMenuCut"), "triggered"));   // by keyboard: no click
        QVERIFY(closeMenu());
        QTRY_VERIFY(cutDialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(cutDialog, "accept"));
        QTRY_VERIFY(!cutDialog->property("visible").toBool());
        QVERIFY(session->flush());
        QTRY_COMPARE(m_services->slidesFor(0).size(), slides - 1);
        QTRY_VERIFY(!serviceTile(window, 0, 0)->property("isSelected").toBool());
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!deleteDialog->property("visible").toBool());

        // A right-click on another song's slide opens that song in the session and still picks the
        // slide. The dialog says which slide it is.
        QVERIFY(pickWithMenu(1));
        QVERIFY(closeMenu());
        QTRY_VERIFY(serviceTile(window, 1, 0)->property("isSelected").toBool());
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(deleteDialog->property("opened").toBool());
        const QString message = deleteDialog->property("message").toString();
        QVERIFY2(message.contains("\"Amazing grace how sweet the sound\"") && message.contains("\"Song 2\""),
                 qPrintable(message));
    }

    void theDeleteKeyDeletesARightClickedLibrarySongTile()
    {
        QVERIFY(m_songs->createFromPaste("Library Song", "Verse 1\nFirst\n\nSecond\n\nChorus\nThird\n"));
        m_services->showLibrarySong();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *dialog = window->findChild<QObject *>("showSlideDeleteDialog");
        QVERIFY(menu && dialog);
        QVERIFY(clickCentre(window, item(window, "slideTile0"), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(dialog->property("opened").toBool());
    }

    // While a busy library holds an edit that adds a slide, Show still lists the stored song. The session
    // refuses a right-clicked slide, the menu says why, and the tile isn't picked. Once the edit saves,
    // that key names the new slide, which must not become the picked one (#560).
    void aRightClickTheBusyLibraryRefusesPicksNoTile_data()
    {
        QTest::addColumn<bool>("inService");
        QTest::newRow("a service's tile") << true;
        QTest::newRow("a library song's tile") << false;
    }
    void aRightClickTheBusyLibraryRefusesPicksNoTile()
    {
        QFETCH(bool, inService);
        QQuickWindow *window = shortSongWindow(inService);
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *deleteDialog = window->findChild<QObject *>("showSlideDeleteDialog");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && deleteDialog && session);
        const auto tile = [&](int i) {
            return inService ? serviceTile(window, 0, i) : item(window, QStringLiteral("slideTile%1").arg(i));
        };
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!session->duplicateSlide(shortSongKey(0)).isEmpty());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
            QVERIFY(clickCentre(window, tile(1), Qt::RightButton));
            QTRY_VERIFY(menu->property("opened").toBool());
            QQuickItem *note = popupItem(menu, "showSlideMenuRefusal");
            QVERIFY(note && note->isVisible());
            QCOMPARE(note->property("text").toString(), QStringLiteral("The library is in use by another program. Try again soon."));
            QVERIFY(note->implicitWidth() <= note->width());   // the whole message shows
            QMetaObject::invokeMethod(menu, "close");
            QTRY_VERIFY(!menu->property("visible").toBool());
            QVERIFY(!tile(1)->property("isSelected").toBool());
        }
        QTRY_COMPARE(m_songs->selectedSlides().size(), 3);
        QVERIFY(!tile(1)->property("isSelected").toBool());
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!deleteDialog->property("visible").toBool());

        // Now the session selects the slide, so the tile is picked and the menu shows no reason.
        QVERIFY(clickCentre(window, tile(2), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(!popupItem(menu, "showSlideMenuRefusal")->isVisible());
        QMetaObject::invokeMethod(menu, "close");
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(tile(2)->property("isSelected").toBool());
    }

    // The library is free again, but a right-click comes before the session's retry. The click saves the
    // held edit, so the tile was out of date. The menu says to select again, and nothing is picked (#560).
    void aRightClickThatSavesTheHeldEditPicksNoTile()
    {
        QQuickWindow *window = shortSongWindow(true);
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(menu && session);
        QVERIFY(m_services->setItemAdvance(m_services->openId(), itemField(0, "id"), 10, "stay"));
        QQuickItem *tile = serviceTile(window, 0, 1);
        const QString key = shortSongKey(1);
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!session->duplicateSlide(shortSongKey(0)).isEmpty());
            // Each try that finds the library busy lengthens the wait before the retry, up to 2 s.
            // The retry therefore can't run before the click.
            for (int i = 0; i < 4; ++i) {
                QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
                QVERIFY(!session->selectSlidesOf(session->songId(), {key}));
            }
            // A dialog opened now could still be open when the retry saves the edit, and its key would then
            // name another slide (#602).
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
            QVERIFY(clickCentre(window, tile, Qt::RightButton));
            QTRY_VERIFY(menu->property("opened").toBool());
            QVERIFY(popupItem(menu, "showSlideMenuRefusal")->property("text").toString().contains("in use by another program"));
            QVERIFY(!popupItem(menu, "showSlideMenuTime")->isEnabled());
            QMetaObject::invokeMethod(menu, "close");
            QTRY_VERIFY(!menu->property("visible").toBool());
        }
        QCOMPARE(m_services->slidesFor(0).size(), 2);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: an edit saved just now"));
        QVERIFY(clickCentre(window, tile, Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(popupItem(menu, "showSlideMenuRefusal")->property("text").toString(),
                 QStringLiteral("The song's slides have changed. Select the slide again."));
        QVERIFY(!popupItem(menu, "showSlideMenuCopy")->isEnabled());
        QVERIFY(!popupItem(menu, "showSlideMenuTime")->isEnabled());   // it would change the new slide's time (#602)
        QCOMPARE(popupItem(menu, "showSlideMenuTime")->property("toolTip").toString(), QString());
        QMetaObject::invokeMethod(menu, "close");
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTRY_COMPARE(m_services->slidesFor(0).size(), 3);
        for (int i = 0; i < 3; ++i)
            QVERIFY(!serviceTile(window, 0, i)->property("isSelected").toBool());
    }

    // Edit holds an edit that the library was too busy to save, and a right-click on the selection saves it
    // (#567). That ends the selection, but the menu still opens for the slides that were selected.
    void aRightClickThatSavesAHeldEditKeepsTheSelectionsMenu_data()
    {
        QTest::addColumn<int>("editedItem");
        QTest::newRow("the selected song's edit") << 1;
        QTest::newRow("another song's edit") << 0;
    }
    void aRightClickThatSavesAHeldEditKeepsTheSelectionsMenu()
    {
        QFETCH(int, editedItem);
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(m_services->goLive(1, 0));
        session->setSongId(itemField(editedItem, "songId"));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        const QString songId = itemField(1, "songId");
        const QStringList keys = selection->keysOf(songId);
        QCOMPARE(keys.size(), 3);
        QQuickItem *tile = serviceTile(window, 1, 1);
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            // Each try lengthens the wait before the retry, so the retry can't run before the click.
            for (int i = 0; i < 5; ++i)
                session->setTitle(QStringLiteral("Title %1").arg(i));
        }
        QCOMPARE(selection->count(), 3);
        QVERIFY(clickCentre(window, tile, Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(m_songs->loadSong(QUuid::fromString(itemField(editedItem, "songId")))->title, QStringLiteral("Title 4"));
        QCOMPARE(popupItem(menu, "showSlideMenuCount")->property("text").toString(), QStringLiteral("3 slides"));
        QVERIFY(popupItem(menu, "showSlideMenuTransitions")->isEnabled());
        QCOMPARE(session->songId(), songId);
        QCOMPARE(session->selectedKeys(), keys);
    }

    // A left click picks a disabled slide without asking the session (#557). If the session then refuses
    // a key, Show says why. Show drops the pick once the held edit saves, because the slide's key then
    // names the new slide (#560).
    void aDisabledSlidePickedWhileTheLibraryIsBusyIsDroppedOnceItSaves()
    {
        QQuickWindow *window = shortSongWindow(true);
        auto *deleteDialog = window->findChild<QObject *>("showSlideDeleteDialog");
        auto *refused = window->findChild<QObject *>("showSlideRefusedDialog");
        auto *session = window->findChild<SongEditor *>();
        QVERIFY(deleteDialog && refused && session);
        QVERIFY(session->selectSlidesOf(session->songId(), {shortSongKey(1)}));
        session->setSlideEnabled(false);
        QVERIFY(session->flush());
        QTRY_COMPARE(m_services->slidesFor(0).value(1).toMap().value("liveIndex").toInt(), -1);
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!session->duplicateSlide(shortSongKey(0)).isEmpty());
            QVERIFY(clickCentre(window, serviceTile(window, 0, 1)));
            QVERIFY(serviceTile(window, 0, 1)->property("isSelected").toBool());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
            QTest::keyClick(window, Qt::Key_Delete);
            QTRY_VERIFY(refused->property("opened").toBool());
            QVERIFY(!deleteDialog->property("visible").toBool());
            QMetaObject::invokeMethod(refused, "close");
            QTRY_VERIFY(!refused->property("visible").toBool());

            // The Edit menu's keys say why too. They don't clear the pick, so the slide stays picked.
            QVERIFY(clickCentre(window, serviceTile(window, 0, 1)));
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("wasn't selected: the library is busy"));
            QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
            QTRY_VERIFY(refused->property("opened").toBool());
            QCOMPARE(refused->property("title").toString(), QStringLiteral("Couldn't copy the slide"));
            QCOMPARE(popupItem(refused, "showSlideRefusedText")->property("text").toString(),
                     QStringLiteral("The library is in use by another program. Try again soon."));
            QMetaObject::invokeMethod(refused, "close");
            QTRY_VERIFY(!refused->property("visible").toBool());
            QVERIFY(serviceTile(window, 0, 1)->property("isSelected").toBool());
        }
        QTRY_COMPARE(m_services->slidesFor(0).size(), 3);
        QVERIFY(!serviceTile(window, 0, 1)->property("isSelected").toBool());
        QVERIFY(!m_live->hasSlide());
    }

    // UI smoke test: right-clicking a library song's tile in Show mode opens ShowSlideMenu,
    // selects that slide in the session, and disables/re-enables it in place (#534).
    void rightClickingALibrarySongTileOpensTheSlideMenu()
    {
        QVERIFY(m_songs->createFromPaste("Library Song", "Verse 1\nFirst\n\nSecond\n\nChorus\nThird\n"));
        m_services->showLibrarySong();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        QQuickItem *tile0 = nullptr;
        QTRY_VERIFY((tile0 = findItem(window->contentItem(), QStringLiteral("slideTile0"))) != nullptr);
        QVERIFY(menu && session);
        QVERIFY(!tile0->property("dimmed").toBool());

        const QString key0 = m_songs->selectedSlides().value(0).toMap().value("slideKey").toString();
        QVERIFY(!key0.isEmpty());

        QVERIFY(clickCentre(window, tile0, Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(session->selectedKeys(), QStringList{key0});
        QVERIFY(popupItem(menu, "showSlideMenuQuickEdit")->isEnabled());
        QVERIFY(popupItem(menu, "showSlideMenuDisable")->isEnabled());
        QCOMPARE(popupItem(menu, "showSlideMenuDisable")->property("text").toString(), QStringLiteral("Disable"));

        // Disable slide 0 through the menu: the tile stays visible and dimmed, and clicking it
        // does not take it live; clicking slide 1 (grid index 1, liveIndex 0) takes "Second" live.
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuDisable")));
        QTRY_VERIFY(!menu->property("opened").toBool());
        QTRY_VERIFY(!session->slideEnabled());
        QVERIFY(session->flush());
        QTRY_COMPARE(m_songs->selectedSlides().value(0).toMap().value("liveIndex").toInt(), -1);
        const auto tileAt = [&](int i) {
            return findItem(window->contentItem(), QStringLiteral("slideTile%1").arg(i));
        };
        QTRY_VERIFY(tileAt(0) && tileAt(0)->property("dimmed").toBool());
        QVERIFY(clickCentre(window, tileAt(0), Qt::LeftButton));
        QVERIFY(!m_live->hasSlide());

        // Clicking tile 1 while tile 0 is disabled must use liveIndex (0 = "Second"), not grid index (1).
        QTRY_VERIFY(tileAt(1) != nullptr);
        QVERIFY(clickCentre(window, tileAt(1), Qt::LeftButton));
        QTRY_COMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->currentText(), QStringLiteral("Second"));
        QTRY_VERIFY(tileAt(1) && tileAt(1)->property("isCurrent").toBool());

        // Right-clicking the dimmed tile offers Enable again; re-enabling updates the live library
        // song in place so "Second" stays on air (now at slideIndex 1) and tile 1 stays current.
        QVERIFY(clickCentre(window, tileAt(0), Qt::RightButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(popupItem(menu, "showSlideMenuDisable")->property("text").toString(), QStringLiteral("Enable"));
        QVERIFY(clickCentre(window, popupItem(menu, "showSlideMenuDisable")));
        QTRY_VERIFY(!menu->property("opened").toBool());
        QTRY_VERIFY(session->slideEnabled());
        QVERIFY(session->flush());
        QTRY_COMPARE(m_songs->selectedSlides().value(0).toMap().value("liveIndex").toInt(), 0);
        QTRY_VERIFY(tileAt(0) && !tileAt(0)->property("dimmed").toBool());
        QCOMPARE(m_live->currentText(), QStringLiteral("Second"));
        QCOMPARE(m_live->slideIndex(), 1);
        QTRY_VERIFY(tileAt(1) && tileAt(1)->property("isCurrent").toBool());

        // Clicking tile 2 takes "Third" live at slideIndex 2.
        QTRY_VERIFY(tileAt(2) != nullptr);
        QVERIFY(clickCentre(window, tileAt(2), Qt::LeftButton));
        QTRY_COMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->currentText(), QStringLiteral("Third"));
    }

private:
    [[nodiscard]] static bool commandClick(QQuickWindow *window, QQuickItem *item)
    {
        if (!item)
            return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centreOf(*item));
        return true;
    }

    // Right-clicks a slide in the grid and waits for its menu.
    [[nodiscard]] static bool openSlideMenu(QQuickWindow *window, int itemIndex, int slide)
    {
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        return menu && clickCentre(window, serviceTile(window, itemIndex, slide), Qt::RightButton)
               && QTest::qWaitFor([menu] { return menu->property("opened").toBool(); });
    }

    // Picks a theme in the open slide menu, then closes the menu. On the offscreen platform, clicking a
    // submenu's item doesn't trigger it.
    [[nodiscard]] static bool pickTheme(QQuickWindow *window, const QString &templateId)
    {
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *themes = menu->findChild<QObject *>("showSlideMenuThemes");
        return clickCentre(window, submenuItem(menu, themes))
               && QTest::qWaitFor([themes] { return themes->property("opened").toBool(); })
               && QMetaObject::invokeMethod(popupItem(themes, "showSlideMenuTheme_" + templateId), "triggered")
               && QMetaObject::invokeMethod(menu, "close")
               && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
    }

    // How many of the stored song's slides have a template of their own.
    int themedSlides(const QUuid &songId) const
    {
        int count = 0;
        const Song song = *m_songs->loadSong(songId);
        for (const Group &g : song.groups) {
            for (int i = 0; i < g.slides.size(); ++i)
                count += overrideTemplateId(g.slideOverride(i)).isNull() ? 0 : 1;
        }
        return count;
    }

    // The operator window shows a song with the slides One and Two, either as a service's only item or as
    // the library's selected song. The song is open in the session.
    QQuickWindow *shortSongWindow(bool inService)
    {
        if (!m_songs->createFromPaste("Short", "Verse 1\nOne\n\nTwo\n"))
            qFatal("couldn't create the test song");
        if (inService) {
            if (!m_services->createService("Sunday") || !m_services->addSong(m_songs->selectedId()))
                qFatal("couldn't create the test service");
        } else {
            m_services->showLibrarySong();
        }
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        window->findChild<SongEditor *>()->setSongId(m_songs->selectedId());
        return window;
    }

    QString shortSongKey(int slide) const
    {
        return slideKey(m_songs->loadSong(QUuid::fromString(m_songs->selectedId()))->groups[0].id, slide);
    }

    // Picks the choice with `value` in a combo box, as the operator does.
    static void choose(QQuickItem *combo, const QString &value)
    {
        QVERIFY(combo);
        int index = -1;
        QVERIFY(QMetaObject::invokeMethod(combo, "indexOfValue", Q_RETURN_ARG(int, index), Q_ARG(QVariant, value)));
        QVERIFY(index >= 0);
        combo->setProperty("currentIndex", index);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index)));
    }

    static void tileViews()
    {
        QTest::addColumn<int>("view");
        QTest::addColumn<QString>("row");
        QTest::newRow("grid") << int(ServiceGridSettings::Grid) << QStringLiteral("serviceTile");
        QTest::newRow("list") << int(ServiceGridSettings::List) << QStringLiteral("serviceListRow");
    }

    static void allViews()
    {
        tileViews();
        QTest::newRow("text") << int(ServiceGridSettings::Text) << QStringLiteral("serviceTextRow");
    }

    // Disables item `itemIndex`'s slide on tile `tile` through the slide menu, as the operator does.
    // Returns whether that worked. Call it in QVERIFY.
    bool disableThroughMenu(QQuickWindow *window, int itemIndex, int tile,
                            const QString &row = QStringLiteral("serviceTile"))
    {
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *session = window->findChild<SongEditor *>();
        if (!menu || !session || !clickCentre(window, serviceTile(window, itemIndex, tile, row), Qt::RightButton)
            || !QTest::qWaitFor([&] { return menu->property("opened").toBool(); })
            || !clickCentre(window, popupItem(menu, "showSlideMenuDisable"))
            || !QTest::qWaitFor([&] { return !session->slideEnabled(); }) || !session->flush())
            return false;
        return QTest::qWaitFor([&] {
            return !menu->property("opened").toBool()
                   && m_services->slidesFor(itemIndex).value(tile).toMap().value("liveIndex").toInt() == -1;
        });
    }

    static void rowViews()
    {
        QTest::addColumn<int>("view");
        QTest::addColumn<QString>("row");
        QTest::newRow("list") << int(ServiceGridSettings::List) << QStringLiteral("serviceListRow");
        QTest::newRow("text") << int(ServiceGridSettings::Text) << QStringLiteral("serviceTextRow");
    }

    ServiceGridSettings *gridSettings() const
    {
        return m_engine->singletonInstance<ServiceGridSettings *>("Visualis.Ui", "ServiceGridSettings");
    }

    // Every SlideTile the list has made, shown, hidden, or waiting to be reused, once it has
    // stopped making them: rows beyond the view are made a few at a time.
    static int tileCount(QQuickItem *grid)
    {
        const auto count = [grid] {
            int tiles = 0;
            forEachItem(grid, [&](QQuickItem *i) {
                tiles += QByteArray(i->metaObject()->className()).startsWith("SlideTile");
            });
            return tiles;
        };
        int last = count();
        for (int waited = 0; waited < 5000; waited += 250) {
            QTest::qWait(250);
            if (const int now = count(); now == last)
                return now;
            else
                last = now;
        }
        return last;
    }

    // A service of `songs` songs of `slides` slides each, the window active, nothing live.
    QQuickWindow *longServiceWindow(int songs, int slides)
    {
        QString lyrics = QStringLiteral("Verse 1\n");
        for (int i = 0; i < slides; ++i)
            lyrics += QStringLiteral("Line %1\n\n").arg(i + 1);
        if (!m_services->createService("Long"))
            qFatal("couldn't create the test service");
        for (int i = 0; i < songs; ++i) {
            if (!m_songs->createFromPaste(QStringLiteral("Song %1").arg(i + 1), lyrics))
                qFatal("couldn't create a test song");
            m_services->addSong(m_songs->selectedId());
        }
        m_services->select(0);
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        return window;
    }

    // The service grid's model row that shows slide `slide` of item `itemIndex`, or -1 if there is
    // none. A `slide` of -1 means the item's header.
    static int rowOf(QQuickItem *grid, int itemIndex, int slide)
    {
        int row = -1;
        QMetaObject::invokeMethod(grid->property("model").value<QObject *>(), "rowOf", Q_RETURN_ARG(int, row),
                                  Q_ARG(int, itemIndex), Q_ARG(int, slide));
        return row;
    }

    // Scrolls the service grid until the top of item `itemIndex`'s header is `y` px below the view's top.
    // Returns whether the header reached that position.
    static bool scrollHeaderTo(QQuickItem *grid, int itemIndex, qreal y)
    {
        const int header = rowOf(grid, itemIndex, -1);
        QMetaObject::invokeMethod(grid, "positionViewAtIndex", Q_ARG(int, header), Q_ARG(int, 0));   // ListView.Beginning
        return QTest::qWaitFor([grid, header, y] {
            QQuickItem *row = placedItem(grid, header);
            if (!row)
                return false;
            grid->setProperty("contentY", row->y() - y);
            row = placedItem(grid, header);   // the scroll can rebuild rows
            return row && qAbs(row->mapToItem(grid, QPointF()).y() - y) < 1;
        });
    }

    // Whether the row showing slide `slide` of item `itemIndex` is the row at the top of the
    // service grid. A `slide` of -1 means the item's header. The test asks the grid for the row,
    // because a row waiting for reuse keeps its name.
    static bool rowAtTop(QQuickItem *grid, int itemIndex, int slide)
    {
        const int row = rowOf(grid, itemIndex, slide);
        QQuickItem *placed = row >= 0 ? placedItem(grid, row) : nullptr;
        return placed && qAbs(placed->mapToItem(grid, QPointF(0, 0)).y()) < 1;
    }
    static bool headerAtTop(QQuickItem *grid, int itemIndex) { return rowAtTop(grid, itemIndex, -1); }
    static bool firstSlideAtTop(QQuickItem *grid, int itemIndex) { return rowAtTop(grid, itemIndex, 0); }

    // Whether `item` is on show inside the list's viewport.
    static bool inView(QQuickItem *list, QQuickItem *item)
    {
        if (!item->isVisible())
            return false;
        const QRectF r = item->mapRectToItem(list, QRectF(0, 0, item->width(), item->height()));
        return r.top() >= 0 && r.bottom() <= list->height();
    }

    // `gestures` trackpad swipes over the list, `dy` px a step (negative scrolls down), as macOS
    // sends them: pixel deltas marked synthesized by the system, in phases begin, updates, end,
    // then momentum. `afterEach` runs after every event.
    static void trackpadScroll(QQuickWindow *window, QQuickItem *list, int dy, int gestures,
                               const std::function<void()> &afterEach)
    {
        const QPointF at = list->mapToScene(QPointF(list->width() / 2, list->height() / 2));
        const auto send = [&](int step, Qt::ScrollPhase phase) {
            QWheelEvent event(at, window->mapToGlobal(at), QPoint(0, step), QPoint(0, step * 3), Qt::NoButton,
                              Qt::NoModifier, phase, false, Qt::MouseEventSynthesizedBySystem);
            QGuiApplication::sendEvent(window, &event);
            QTest::qWait(16);
            afterEach();
        };
        for (int g = 0; g < gestures; ++g) {
            send(0, Qt::ScrollBegin);
            for (int i = 0; i < 10; ++i)
                send(dy, Qt::ScrollUpdate);
            send(0, Qt::ScrollEnd);
            for (int i = 0; i < 10; ++i)
                send(dy * 3 / 4, Qt::ScrollMomentum);
        }
    }

    static QRectF sceneRect(QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); }

    // The grabbed window's pixel under the scene point `at`. It is sampled at the pixel's center, so
    // rounding can't move a sample outside an item that is at a fractional x.
    static QColor pixelAt(const QImage &image, const QPointF &at)
    {
        const QPointF p = (at + QPointF(0.5, 0.5)) * image.devicePixelRatio();
        return image.pixelColor(int(p.x()), int(p.y()));
    }

    // Whether the list has a row or tile named `name` on show: a recycled one may not exist.
    static bool shownIn(QQuickItem *list, const QString &name)
    {
        QQuickItem *found = findItem(list, name);
        return found && inView(list, found);
    }

    // Counts how many of item `itemIndex`'s tiles are visible, or how many of its rows named
    // `name`. Only rows the list has placed count. The list keeps a removed row with its old names
    // until it reuses the row, and a recycled row hides the tiles it doesn't need.
    static int shownTiles(QQuickWindow *window, int itemIndex, const QString &name = QStringLiteral("serviceTile"))
    {
        QQuickItem *grid = item(window, "serviceGrid");
        const QString prefix = QStringLiteral("%1%2_").arg(name).arg(itemIndex);
        int shown = 0;
        const int rows = grid->property("count").toInt();
        for (int row = 0; row < rows; ++row) {
            if (QQuickItem *placed = placedItem(grid, row)) {
                forEachItem(placed, [&](QQuickItem *i) {
                    shown += i->objectName().startsWith(prefix) && i->isVisible();
                });
            }
        }
        return shown;
    }

};

QTEST_MAIN(ShowViewTest)
#include "tst_showview.moc"

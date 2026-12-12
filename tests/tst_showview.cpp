#include "operatorharness.h"

#include "library/medialibrary.h"
#include "library/songeditor.h"
#include "live/livejournal.h"
#include "live/recovery.h"
#include "otherprogram.h"

#include <QImage>
#include <QSqlError>
#include <QSqlQuery>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Show mode's whole service (#156): every item's slides under its header, run by clicks and
// keys, following what's live.
class ShowViewTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // Opening another service while an item is on screen leaves that item's service live.
    void openingAnotherServiceKeepsTheLiveOnesName()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->liveServiceIdString(), sunday);

        QVERIFY(m_services->createService("Evening"));
        QCOMPARE(m_live->liveServiceIdString(), sunday);   // Sunday's song is still on screen
        QCOMPARE(m_live->serviceIdString(), sunday);
        QVERIFY(m_services->openService(sunday));
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->itemIndex(), 0);
    }

    // Show shows the whole open service until the operator picks a library song, and again
    // once they pick an item or open a service.
    void aPickedLibrarySongIsShownUntilTheServiceIsPickedAgain()
    {
        makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(!m_services->showsLibrarySong());
        m_services->showLibrarySong();
        QVERIFY(m_services->showsLibrarySong());
        m_services->select(0);
        QVERIFY(!m_services->showsLibrarySong());
        m_services->showLibrarySong();
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(!m_services->showsLibrarySong());
    }

    void songItemsNameTheirSong()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addHeader(m_services->openId(), "Offering"));
        const QVariantList items = m_services->items();
        QCOMPARE(items[0].toMap().value("songId").toString(), songs[0]);
        QCOMPARE(items[1].toMap().value("songId").toString(), QString());
    }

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

    // #464: a double-click on a dialog's close button over Show's grid. The first click closes the
    // dialog, and the second lands on the slide tile under the button. The tile must not go live.
    void aDoubleClickThatClosesADialogDoesNotGoLive()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QObject *dialog = window->findChild<QObject *>("serviceNameDialog");
        QVERIFY(dialog);
        dialog->setProperty("title", "Rename");   // the header, with its close button, shows only with a title
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *close = dialog->findChild<QQuickItem *>("dialogClose");
        QVERIFY(close);
        const QPoint at = centreOf(*close);
        QCOMPARE(m_live->itemIndex(), -1);   // nothing live yet

        QTest::mouseDClick(window, Qt::LeftButton, {}, at);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(m_live->itemIndex(), -1);

        // Checks that a tile was under the button. A click at that position makes the tile go
        // live once the dialog closes some other way.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTest::mouseClick(window, Qt::LeftButton, {}, at);
        QTRY_VERIFY(m_live->itemIndex() >= 0);
    }

    // #490: the header settings menu drops down over the tiles below the header. A double-click on
    // a color sets the color, and its second click must not put the tile under the menu live.
    void aDoubleClickOnAHeaderColorDoesNotGoLive()
    {
        const auto restore = useDoubleClickInterval(100);
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addHeader(m_services->openId(), "Worship"));
        for (const QString &song : makeSongs({"Song 1", "Song 2"}))
            m_services->addSong(song);
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QObject *menu = window->findChild<QObject *>("headerMenu");
        QObject *colorMenu = window->findChild<QObject *>("headerColorMenu");
        QVERIFY(menu && colorMenu);
        click(window, "gridHeaderSettings0");
        QTRY_VERIFY(menu->property("opened").toBool());
        QQuickItem *colorTitle = nullptr;
        QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, colorTitle), Q_ARG(int, 0)));
        click(window, colorTitle);
        QTRY_VERIFY(colorMenu->property("opened").toBool());
        const QPoint at = centreOf(*item(window, "headerColorBlue"));
        QCOMPARE(m_live->itemIndex(), -1);   // nothing live yet

        QTest::mouseDClick(window, Qt::LeftButton, {}, at);
        QTRY_VERIFY(!menu->property("visible").toBool());
        QCOMPARE(itemField(0, "color"), QStringLiteral("#4A90E2"));
        QCOMPARE(m_live->itemIndex(), -1);

        // Checks that a tile was under the color: a click there after the interval goes live.
        QTest::mouseClick(window, Qt::LeftButton, {}, at, 150);
        QTRY_VERIFY(m_live->itemIndex() >= 0);
    }

    // Another program swaps Song 2's item for a new one playing Song 4 while Song 1 is live.
    // Reopened, the grid shows the new item, and its tile takes exactly that item live (#176).
    void anItemChangedOutsideGoesLiveAsShown()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 0));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        const QString replaced = itemField(1, "id");
        const QString added = QUuid::createUuid().toString(QUuid::WithoutBraces);
        writeOutside("INSERT INTO service_item (id, service_id, position, kind, title, ref_id, arrangement_id, "
                     "custom_sequence, body, service_position, pco_item_id, overrides, import_snapshot, pco_removed) "
                     "SELECT ?, service_id, position, kind, 'Song 4', ?, '', custom_sequence, body, service_position, "
                     "pco_item_id, overrides, import_snapshot, pco_removed FROM service_item WHERE id = ?",
                     {added, itemField(4, "songId"), replaced});
        writeOutside("DELETE FROM service_item WHERE id = ?", {replaced});
        reopen();
        QCOMPARE(itemField(1, "id"), added);

        click(window, serviceTile(window, 1, 1));
        QCOMPARE(m_live->itemIdString(), added);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 4"));
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Another program moves Song 2 (live, at its last slide) ahead of Song 1. Reopened, LIVE
    // marks Song 2's row and NEXT Song 1's, and Next goes where the stored order says (#176).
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

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QTRY_VERIFY(serviceTile(window, 1, 0)->property("isCurrent").toBool());
    }

    // Another program removes Song 2 while Song 1 is live at its last slide. Reopening changes
    // nothing on screen; Next then skips to Song 3 (#176).
    void nextSkipsAnItemRemovedOutside()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 2));
        const QString text = m_live->currentText();
        writeOutside("DELETE FROM service_item WHERE id = ?", {itemField(1, "id")});
        reopen();
        QCOMPARE(itemField(2, "title"), QStringLiteral("Song 3"));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->currentText(), text);
        QTRY_VERIFY(serviceTile(window, 2, 0)->property("isNext").toBool());

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 3"));
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // Reloading the live service never changes the screen, even when another program changed
    // the live item: its tiles keep showing what's live, so a click in it moves within that,
    // and the stored item shows once the service is reopened with another item live (#176).
    void reloadingTheLiveServiceLeavesTheScreenAlone()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
        const QString other = m_songs->selectedId();
        click(window, serviceTile(window, 0, 1));
        const QString text = m_live->currentText();
        const QString background = m_live->backgroundId();
        const QString live = itemField(0, "id");

        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, live});
        reopen();
        QCOMPARE(m_live->currentText(), text);
        QCOMPARE(m_live->backgroundId(), background);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->itemIdString(), live);
        QTRY_COMPARE(tileText(window, 0, 1), text);

        click(window, serviceTile(window, 0, 0));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->currentText(), tileText(window, 0, 0));

        click(window, serviceTile(window, 1, 0));
        reopen();
        QTRY_COMPARE(tileText(window, 0, 0), QStringLiteral("Uno"));
        click(window, serviceTile(window, 0, 0));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Uno"));
    }

    // Edits to other items keep the live item as on screen after another program changed
    // it, while Next follows the stored list; an edit of the live item itself brings in what's
    // stored (#176 review).
    void unrelatedEditsKeepTheLiveItemAsShown()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
        const QString other = m_songs->selectedId();
        const QString sunday = m_services->openId();
        click(window, serviceTile(window, 0, 1));
        const QString text = m_live->currentText();
        const QString live = itemField(0, "id");
        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, live});
        reopen();

        QVERIFY(m_services->moveItem(4, 1));   // Song 4 right after the live item
        QVERIFY(m_services->addHeader(sunday, "Closing"));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->currentText(), text);
        QTRY_COMPARE(tileText(window, 0, 1), text);
        click(window, serviceTile(window, 0, 2));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(itemField(1, "title"), QStringLiteral("Closing"));   // added after the selected item
        QCOMPARE(itemField(2, "title"), QStringLiteral("Song 4"));
        QCOMPARE(m_live->nextItemIdString(), itemField(2, "id"));

        QVERIFY(m_services->setItemBackground(sunday, live, importImage("Blue")));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Dos"));
        QTest::keyClick(window, Qt::Key_Space);   // Dos is Other's last slide
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 4"));
    }

    // A service this app just wrote (a Planning Center import) is opened as stored, and the
    // live item takes its new rendering at once, as before #176.
    void anAddedServiceUpdatesTheLiveItem()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
        const QString other = m_songs->selectedId();
        click(window, serviceTile(window, 0, 1));
        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, itemField(0, "id")});
        QVERIFY(m_services->openAdded(m_services->openId()));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Dos"));
        QTRY_COMPARE(tileText(window, 0, 1), QStringLiteral("Dos"));
    }

    // LIVE and NEXT mark the slides Next steps through, across items and past a header.
    void nextCrossesItemBoundaries()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(!serviceTile(window, 0, 0)->property("isNext").toBool());   // viewing alone doesn't arm Next
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(!m_live->hasSlide());
        QCOMPARE(m_live->itemIdString(), QString());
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

    // Picking an item in the sidebar brings its header into view.
    void selectingAnItemScrollsToIt()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader11")));
        m_services->select(0);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader0")));

        // Picking the selected item again, back from a library song, still brings it into view.
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader11")));
        QMetaObject::invokeMethod(grid, "positionViewAtBeginning");
        m_services->showLibrarySong();
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader11")));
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

        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_services->goLive(0));
        QTRY_VERIFY(!banner->isVisible());
    }

    // A song item's header opens its song in the editor.
    void editOnAHeaderEditsItsSong()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(!item(window, "gridEdit2")->isVisible());   // the Offering header has no song
        click(window, item(window, "gridEdit1"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QTRY_COMPARE(findItem(item(window, "editView"), "songTitle")->property("text").toString(),
                     QStringLiteral("Song 2"));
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

    // A pick brings the picked item into view, and the next slide change goes back to live (#184).
    void aPickThenNextScrollsToTheLiveSlide()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile0_0")));
        m_services->select(7);
        QTRY_VERIFY(inView(grid, item(window, "gridHeader7")));
        QVERIFY(!shownIn(grid, "serviceTile0_1"));
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(shownIn(grid, "serviceTile0_1"), 1000);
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

    // #163: browsing service B while A is live must not change A's outputs, background, or
    // what Next does. Clicking an item in B takes it live on audience and stage, and Next
    // then steps through B.
    void browsingAnotherServiceDoesNotChangeLiveBackgroundOrNext()
    {
        QVERIFY(m_songs->createFromPaste("Song 1", "Verse 1\nSunday one a\n\nSunday one b\n\nChorus\nSunday one c\n"));
        const QString song1 = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Song 2", "Verse 1\nSunday two a\n\nSunday two b\n"));
        const QString song2 = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Song 3", "Verse 1\nEvening three a\n\nEvening three b\n\nChorus\nEvening three c\n"));
        const QString song3 = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Song 4", "Verse 1\nEvening four a\n\nEvening four b\n"));
        const QString song4 = m_songs->selectedId();
        const QString eveningBg = importImage("EveningBg");

        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QVERIFY(m_services->addSong(song3));
        QVERIFY(m_services->addSong(song4));
        QVERIFY(m_services->setServiceBackground(evening, eveningBg));

        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(song1));
        QVERIFY(m_services->addSong(song2));

        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        auto *stage = window->findChild<QQuickWindow *>("stageOutput");
        QVERIFY(audience && stage);
        QQuickItem *audienceLyrics = findItem(audience->contentItem(), "audienceLyrics");
        QVERIFY(audienceLyrics);
        auto stageText = [&](const QString &source) {
            QString out;
            QQuickItem *stageView = findItem(stage->contentItem(), "stageDisplay");
            QMetaObject::invokeMethod(stageView, "textFor", Q_RETURN_ARG(QString, out), Q_ARG(QString, source));
            return out;
        };

        // Take Sunday's Song 1 live by clicking its first slide tile.
        click(window, serviceTile(window, 0, 0));
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(audienceLyrics->property("text").toString(), QStringLiteral("Sunday one a"));
        QCOMPARE(stageText("current_slide"), QStringLiteral("Sunday one a"));
        QCOMPARE(stageText("next_slide"), QStringLiteral("Sunday one b"));

        // Browse Evening via the sidebar: UI switches to Evening, nothing live changes.
        QQuickItem *eveningRow = serviceRow(window, evening);
        QVERIFY(eveningRow);
        click(window, eveningRow);
        QCOMPARE(m_services->openId(), evening);
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(audienceLyrics->property("text").toString(), QStringLiteral("Sunday one a"));
        QCOMPARE(stageText("current_slide"), QStringLiteral("Sunday one a"));

        QQuickItem *banner = item(window, "liveElsewhere");
        QTRY_VERIFY(banner->isVisible());
        QVERIFY2(banner->property("text").toString().contains("Live: Sunday"),
                 qPrintable(banner->property("text").toString()));

        QQuickItem *eveningTile0 = serviceTile(window, 0, 0);
        QVERIFY(!eveningTile0->property("isCurrent").toBool());
        QVERIFY(!eveningTile0->property("isNext").toBool());

        // Advancing within Sunday's Song 1 keeps no background (never picks up Evening's default).
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(audienceLyrics->property("text").toString(), QStringLiteral("Sunday one b"));
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->backgroundId(), QString());

        // From Sunday's Song 1's last slide, Next continues into Sunday's Song 2, while Evening stays viewed.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 2"));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(audienceLyrics->property("text").toString(), QStringLiteral("Sunday two a"));
        QCOMPARE(stageText("current_slide"), QStringLiteral("Sunday two a"));
        QCOMPARE(m_services->openId(), evening);

        // Previous also steps back within Sunday, not Evening.
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(m_services->openId(), evening);

        // Clicking Evening's first song makes Evening the live service on audience and stage
        // in one LiveState transition, with its default background, and Next then steps through Evening.
        QSignalSpy liveChanges(m_live, &LiveState::changed);
        click(window, serviceTile(window, 0, 0));
        QCOMPARE(liveChanges.count(), 1);
        QCOMPARE(m_live->serviceIdString(), evening);
        QCOMPARE(m_live->liveServiceIdString(), evening);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 3"));
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->backgroundId(), eveningBg);
        QCOMPARE(audienceLyrics->property("text").toString(), QStringLiteral("Evening three a"));
        QCOMPARE(stageText("current_slide"), QStringLiteral("Evening three a"));
        QCOMPARE(stageText("next_slide"), QStringLiteral("Evening three b"));
        QTRY_VERIFY(!banner->isVisible());

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 2);
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 4"));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(audienceLyrics->property("text").toString(), QStringLiteral("Evening four a"));
    }

    // #163: pressing Return on a non-slide item (a header) in a viewed service leaves the
    // live service untouched; pressing Return on a song item takes the viewed service live.
    void returnOnAHeaderInAViewedServiceDoesNotDisturbWhatsLive()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));

        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QVERIFY(m_services->addHeader(evening, "Worship"));
        QVERIFY(m_services->addSong(songs[1]));

        QVERIFY(m_services->openService(sunday));
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QVERIFY(m_services->goLive(0, 0));
        QCOMPARE(m_live->serviceIdString(), sunday);

        QVERIFY(m_services->openService(evening));
        m_services->select(0);   // "Worship" header
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));

        m_services->select(1);   // Song 2
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(m_live->serviceIdString(), evening);
        QCOMPARE(m_live->liveServiceIdString(), evening);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 2"));
    }

    // #163: editing a song used by the live service updates what's live even while another
    // service is open for viewing.
    void editsToTheLiveServicesSongReachLiveWhileViewingAnotherService()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0, 0));

        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QVERIFY(m_services->addSong(songs[1]));
        QCOMPARE(m_services->openId(), evening);

        QQuickWindow *window = loadOperatorWindow();
        auto *editor = window->findChild<SongEditor *>();
        QVERIFY(editor);
        editor->setSongId(songs[0]);
        editor->applyLyrics(QStringLiteral("Verse 1\nUpdated live lyric\n"));
        QVERIFY(editor->flush());

        QCOMPARE(m_services->openId(), evening);
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->currentText(), QStringLiteral("Updated live lyric"));
    }

    // Relinking the kept live item to another song is an edit of it: the screen and its tiles
    // take the new song at once (#176 review).
    void relinkingTheKeptLiveItemShowsTheNewSong()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
        const QString other = m_songs->selectedId();
        click(window, serviceTile(window, 0, 1));
        reopen();

        QVERIFY(m_services->relinkSong(m_services->openId(), itemField(0, "id"), other));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Dos"));
        QTRY_COMPARE(tileText(window, 0, 1), QStringLiteral("Dos"));
    }

    // Removing the kept live item ends its keeping: if another program puts an item back
    // under its id, an unrelated edit shows that item as stored (#176 review).
    void removingTheKeptLiveItemStopsKeepingIt()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
        const QString other = m_songs->selectedId();
        const QString sunday = m_services->openId();
        click(window, serviceTile(window, 0, 1));
        reopen();
        const QString live = itemField(0, "id");
        QVERIFY(m_services->removeItem(sunday, live));

        writeOutside("INSERT INTO service_item (id, service_id, position, kind, title, ref_id, arrangement_id, "
                     "custom_sequence, body, service_position, pco_item_id, overrides, import_snapshot, pco_removed) "
                     "SELECT ?, service_id, -1, kind, 'Other', ?, '', custom_sequence, body, service_position, "
                     "pco_item_id, overrides, import_snapshot, pco_removed FROM service_item WHERE id = ?",
                     {live, other, itemField(0, "id")});
        QVERIFY(m_services->renameService(sunday, "Sunday morning"));
        QCOMPARE(itemField(0, "id"), live);
        QTRY_COMPARE(tileText(window, 0, 0), QStringLiteral("Uno"));
    }

    // An edit of the kept live item's song shows at once, rendered from the item as it went
    // live, not as another program has stored it since; also while another service is open.
    void editsToTheKeptLiveItemsSongReachLive()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_songs->createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
        const QString other = m_songs->selectedId();
        const QString song1 = itemField(0, "songId");
        click(window, serviceTile(window, 0, 0));
        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, itemField(0, "id")});
        reopen();
        QVERIFY(m_services->createService("Evening"));

        auto *editor = window->findChild<SongEditor *>();
        QVERIFY(editor);
        editor->setSongId(song1);
        editor->applyLyrics(QStringLiteral("Verse 1\nUpdated live lyric\n"));
        QVERIFY(editor->flush());
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Updated live lyric"));
    }

    // Crash recovery keeps the journal's live item on screen and in the grid, though another
    // program changed it in storage, while Next follows the service as stored (#176 review).
    void crashRecoveryKeepsTheJournalsLiveItem()
    {
        const QString folder = m_dir.filePath(QStringLiteral("recover-%1").arg(++m_libraries));
        const QString journal = m_dir.filePath(QStringLiteral("recover-%1.json").arg(m_libraries));
        QString other;
        QString text;
        QString liveItem;
        QString removed;
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QStringList ids;
            for (const QString &title : {"Song 1", "Song 2", "Song 3"}) {
                QVERIFY(songs.createFromPaste(title, kLyrics));
                ids << songs.selectedId();
            }
            QVERIFY(songs.createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
            other = songs.selectedId();

            LiveState live;
            Recovery recovery;
            recovery.start(journal, &live);
            ServiceList services(&songs, &live);
            QVERIFY(services.createService("Sunday"));
            for (const QString &id : ids)
                QVERIFY(services.addSong(id));
            QVERIFY(services.goLive(0, 1));
            text = live.currentText();
            liveItem = services.items()[0].toMap().value("id").toString();
            removed = services.items()[1].toMap().value("id").toString();
            // Process dies here without recovery.finish().
        }
        {
            OtherProgram program(folder);
            QSqlQuery q(program.database());
            QVERIFY(q.exec(QStringLiteral("UPDATE service_item SET ref_id = '%1' WHERE id = '%2'").arg(other, liveItem)));
            QVERIFY(q.exec(QStringLiteral("DELETE FROM service_item WHERE id = '%1'").arg(removed)));
        }

        SongLibrary songs;
        QVERIFY(songs.openLibrary(folder));
        MediaLibrary media(&songs);   // so resumeLive's media check runs
        LiveState live;
        ServiceList services(&songs, &live, &media);
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();

        QCOMPARE(live.songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.currentText(), text);
        QCOMPARE(services.selectedIndex(), 0);
        QCOMPARE(services.slidesFor(0).value(1).toMap().value("text").toString(), text);
        QVERIFY(live.next());
        QVERIFY(live.next());
        QCOMPARE(live.songTitle(), QStringLiteral("Song 3"));
    }

    // A journal from before #93 names the live item but not its song. Recovery keeps it
    // live, and a later song change doesn't lose its slides or call its song gone (#176 review).
    // With a "This service" order (the arrangement is the item's id) it can't be rendered
    // again, so the stored item takes over.
    void aJournalFromBefore93KeepsItsSlidesThroughASongChange_data()
    {
        QTest::addColumn<bool>("customOrder");
        QTest::newRow("arrangement") << false;
        QTest::newRow("custom order") << true;
    }

    void aJournalFromBefore93KeepsItsSlidesThroughASongChange()
    {
        QFETCH(bool, customOrder);
        const QString folder = m_dir.filePath(QStringLiteral("recover-%1").arg(++m_libraries));
        const QString journal = m_dir.filePath(QStringLiteral("recover-%1.json").arg(m_libraries));
        QString text;
        QString other;
        QString liveItem;
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(songs.createFromPaste("Song 1", kLyrics));
            const QString song1 = songs.selectedId();
            QVERIFY(songs.createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"));
            other = songs.selectedId();
            LiveState live;
            ServiceList services(&songs, &live);
            QVERIFY(services.createService("Sunday"));
            QVERIFY(services.addSong(song1));
            if (customOrder) {   // a "This service" order: Chorus first
                const QString sunday = services.openId();
                OtherProgram program(folder);
                QSqlQuery q(program.database());
                QVERIFY(q.exec(QStringLiteral("UPDATE service_item SET custom_sequence = '[\"Chorus\",\"Verse 1\"]' "
                                              "WHERE id = '%1'").arg(services.items()[0].toMap().value("id").toString())));
                QVERIFY(services.createService("Elsewhere"));
                QVERIFY(services.openService(sunday));
            }
            QVERIFY(services.goLive(0, 1));
            QCOMPARE(live.arrangementId() == live.itemId(), customOrder);   // the item's own order
            text = live.currentText();
            liveItem = live.itemIdString();
            LiveSnapshot old;   // as written before #93: the song, no service item
            old.song = live.song();
            old.item = live.itemId();
            old.arrangement = live.arrangementId();
            old.service = live.serviceId();
            old.slideIndex = 1;
            old.savedAt = QDateTime::currentDateTimeUtc();
            QVERIFY(writeJournal(journal, old));
        }
        if (!customOrder) {   // the journal's copy is kept, whatever is stored now
            OtherProgram program(folder);
            QSqlQuery q(program.database());
            QVERIFY(q.exec(QStringLiteral("UPDATE service_item SET ref_id = '%1' WHERE id = '%2'").arg(other, liveItem)));
        }

        SongLibrary songs;
        QVERIFY(songs.openLibrary(folder));
        MediaLibrary media(&songs);
        LiveState live;
        ServiceList services(&songs, &live, &media);
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();
        QCOMPARE(live.currentText(), text);

        QVERIFY(songs.createFromPaste("Song 2", kLyrics));   // a song change
        QCOMPARE(live.heldBack(), QString());
        QCOMPARE(live.currentText(), text);
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(services.slidesFor(0).value(1).toMap().value("text").toString(), text);
    }

    // #163: crash recovery restores the live service's item (with Next continuing in that
    // service) while keeping the service that was being viewed open.
    void crashRecoveryRestoresTheLiveServiceAndReopensTheViewedOne()
    {
        const QString folder = m_dir.filePath(QStringLiteral("recover-%1").arg(++m_libraries));
        const QString journal = m_dir.filePath(QStringLiteral("recover-%1.json").arg(m_libraries));
        QString sunday;
        QString evening;
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(songs.createFromPaste("Song 1", kLyrics));
            const QString song1 = songs.selectedId();
            QVERIFY(songs.createFromPaste("Song 2", kLyrics));
            const QString song2 = songs.selectedId();
            QVERIFY(songs.createFromPaste("Song 3", kLyrics));
            const QString song3 = songs.selectedId();

            LiveState live;
            Recovery recovery;
            recovery.start(journal, &live);
            ServiceList services(&songs, &live);

            QVERIFY(services.createService("Sunday"));
            sunday = services.openId();
            QVERIFY(services.addSong(song1));
            QVERIFY(services.addSong(song2));
            QVERIFY(services.goLive(0, 1));

            QVERIFY(services.createService("Evening"));
            evening = services.openId();
            QVERIFY(services.addSong(song3));
            QCOMPARE(services.openId(), evening);
            QCOMPARE(live.serviceIdString(), sunday);
            // Process dies here without recovery.finish().
        }

        SongLibrary songs;
        QVERIFY(songs.openLibrary(folder));
        LiveState live;
        ServiceList services(&songs, &live);
        QCOMPARE(services.openId(), evening);   // reopened the viewed service

        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();

        QCOMPARE(services.openId(), evening);
        QCOMPARE(live.serviceIdString(), sunday);
        QCOMPARE(live.liveServiceIdString(), sunday);
        QCOMPARE(live.itemIndex(), 0);
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.songTitle(), QStringLiteral("Song 1"));

        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(live.next());
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.songTitle(), QStringLiteral("Song 2"));
        QCOMPARE(services.openId(), evening);
    }

private:
    QString itemField(int index, const char *field) const
    {
        return m_services->items().value(index).toMap().value(field).toString();
    }

    static QString tileText(QQuickWindow *window, int itemIndex, int slide)
    {
        QQuickItem *tile = shownServiceTile(window, itemIndex, slide);
        return tile ? tile->property("slideData").toMap().value("text").toString() : QString();
    }

    // Runs `sql` on a second connection to the library, as another program writing to it
    // would: the app hears nothing about it.
    void writeOutside(const QString &sql, const QVariantList &values)
    {
        OtherProgram other(m_songs->library()->folder());
        QSqlQuery q(other.database());
        q.prepare(sql);
        for (const QVariant &v : values)
            q.addBindValue(v);
        if (!q.exec() || q.numRowsAffected() < 1)
            qFatal("the outside write failed: %s", qPrintable(q.lastError().text()));
    }

    // The operator browses to another service and back to the open one, which reloads it.
    void reopen()
    {
        const QString id = m_services->openId();
        if (!m_services->createService("Elsewhere") || !m_services->openService(id))
            qFatal("couldn't reopen the service");
    }

    QString importImage(const QString &title)
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QTemporaryDir in;
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(Qt::blue);
        const QString file = in.filePath(title + ".png");
        if (!image.save(file))
            qFatal("couldn't write the test image");
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        if (!media->importFiles({QUrl::fromLocalFile(file)}) || !finished.wait(10'000))
            qFatal("the test image didn't import");
        for (const QVariant &a : media->assets())
            if (a.toMap().value("name").toString() == title + ".png")
                return a.toMap().value("id").toString();
        qFatal("no imported asset %s", qPrintable(title));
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

    // Whether the list has a row or tile named `name` on show: a recycled one may not exist.
    static bool shownIn(QQuickItem *list, const QString &name)
    {
        QQuickItem *found = findItem(list, name);
        return found && inView(list, found);
    }

    // How many of item `itemIndex`'s tiles are on show (a recycled row's are hidden).
    static int shownTiles(QQuickWindow *window, int itemIndex)
    {
        const QString prefix = QStringLiteral("serviceTile%1_").arg(itemIndex);
        int shown = 0;
        forEachItem(window->contentItem(), [&](QQuickItem *i) {
            shown += i->objectName().startsWith(prefix) && i->isVisible();
        });
        return shown;
    }

};

QTEST_MAIN(ShowViewTest)
#include "tst_showview.moc"

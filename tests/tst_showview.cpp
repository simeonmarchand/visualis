#include "operatorharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Show mode's whole service (#156): every item's slides under its header, run by clicks and
// keys, following what's live.
class ShowViewTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // Opening another service while an item is on screen leaves that item's service live.
    void openingAnotherServiceKeepsTheLiveOnesName()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_live->liveServiceIdString(), sunday);

        QVERIFY(m_services->createService("Evening"));
        QCOMPARE(m_live->liveServiceIdString(), sunday);   // Sunday's song is still on screen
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

    // LIVE and NEXT mark the slides Next steps through, across items and past a header.
    void nextCrossesItemBoundaries()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QTRY_VERIFY(serviceTile(window, 0, 0)->property("isNext").toBool());   // Next starts the service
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
        click(window, item(window, "itemCollapse1"));
        QTRY_COMPARE(shownTiles(window, 1), 0);
        QCOMPARE(m_services->collapsed(), QStringList{m_services->items()[1].toMap().value("id").toString()});
        QCOMPARE(shownTiles(window, 0), 3);

        click(window, item(window, "itemCollapse1"));
        QTRY_COMPARE(shownTiles(window, 1), 3);
    }

    // Picking an item in the sidebar brings its header into view.
    void selectingAnItemScrollsToIt()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "itemHeader11")));
        m_services->select(0);
        QTRY_VERIFY(inView(grid, item(window, "itemHeader0")));

        // Picking the selected item again, back from a library song, still brings it into view.
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "itemHeader11")));
        QMetaObject::invokeMethod(grid, "positionViewAtBeginning");
        m_services->showLibrarySong();
        m_services->select(11);
        QTRY_VERIFY(inView(grid, item(window, "itemHeader11")));
    }

    // What goes live comes into view, but not while the operator has just scrolled away.
    void theViewFollowsTheLiveSlideUnlessScrolledRecently()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_live->goToItem(11, 5));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile11_5")));

        QVERIFY(QMetaObject::invokeMethod(grid, "flick", Q_ARG(qreal, 0), Q_ARG(qreal, 1500)));
        QTRY_VERIFY(!grid->property("moving").toBool());
        const qreal scrolled = grid->property("contentY").toReal();
        QVERIFY(m_live->goToItem(0, 0));
        QTest::qWait(100);
        QCOMPARE(grid->property("contentY").toReal(), scrolled);   // left where the operator put it

        grid->setProperty("scrollHold", 0);
        QVERIFY(m_live->goToItem(0, 1));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile0_1")));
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

        QVERIFY(serviceTile(window, 49, 9));
        QVERIFY(inView(grid, item(window, "serviceTile49_9")));
        const int atEnd = tileCount(grid);
        QVERIFY2(atEnd < 100, qPrintable(QString::number(atEnd)));

        // A reused tile takes its new slide live, not the one it showed before.
        click(window, item(window, "serviceTile49_9"));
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
        QVERIFY(m_live->goToItem(0));
        QVERIFY(!banner->isVisible());

        QVERIFY(m_services->createService("Evening"));
        QTRY_VERIFY(banner->isVisible());
        QVERIFY2(banner->property("text").toString().contains("Live: Sunday"),
                 qPrintable(banner->property("text").toString()));

        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_live->goToItem(0));
        QTRY_VERIFY(!banner->isVisible());
    }

    // A song item's header opens its song in the editor.
    void editOnAHeaderEditsItsSong()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(!item(window, "itemEdit2")->isVisible());   // the Offering header has no song
        click(window, item(window, "itemEdit1"));
        auto *editorWindow = window->findChild<QQuickWindow *>("songEditorWindow");
        QVERIFY(editorWindow);
        QTRY_VERIFY(editorWindow->isVisible());
        QTRY_COMPARE(findItem(editorWindow->contentItem(), "songTitle")->property("text").toString(),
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

    // Opening the live service again comes back to its live slide, not the top, so a click
    // there doesn't take another song live.
    void reopeningTheLiveServiceShowsItsLiveSlide()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        const QString sunday = m_services->openId();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_live->goToItem(11, 5));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile11_5")));

        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->openService(sunday));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile11_5")));
        click(window, item(window, "serviceTile11_4"));
        QCOMPARE(m_live->itemIndex(), 11);
        QCOMPARE(m_live->slideIndex(), 4);
    }

    // A pick holds the view on what was picked: Next right after doesn't pull it back.
    void aPickHoldsTheViewAgainstNext()
    {
        QQuickWindow *window = longServiceWindow(12, 6);
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(m_live->goToItem(0, 0));
        QTRY_VERIFY(inView(grid, item(window, "serviceTile0_0")));
        m_services->select(7);
        QTRY_VERIFY(inView(grid, item(window, "itemHeader7")));
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::qWait(100);
        QVERIFY(inView(grid, item(window, "itemHeader7")));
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

        QVERIFY(m_live->goToItem(0));
        QTRY_VERIFY(!banner->isVisible());
    }

private:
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

    static void forEachItem(QQuickItem *root, const std::function<void(QQuickItem *)> &visit)
    {
        visit(root);
        for (QQuickItem *child : root->childItems())
            forEachItem(child, visit);
    }

};

QTEST_MAIN(ShowViewTest)
#include "tst_showview.moc"

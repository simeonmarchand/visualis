#include "operatorharness.h"
#include "contrast.h"
#include "fakeplanningcenter.h"
#include "testpco.h"

#include "library/libraryexporter.h"
#include "library/medialibrary.h"
#include "library/sheetprinter.h"
#include "library/slideexporter.h"
#include "library/presentationlibrary.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"
#include "unreadabletable.h"

#include <QImage>
#include <QQmlProperty>

#include <QtQml/qqmlextensionplugin.h>

#include <functional>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The sidebar's source list (#157): the library (Songs, Media), every service with the live
// one badged, and the open service's items with collapsible headers and one filter.
class SidebarTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // #263: the column shows one list at a time, either the songs, the media or the services.
    void eachTabFillsTheColumn()
    {
        QQuickWindow *window = activeOperatorWindow();
        const qreal column = item(window, "sidebar")->height();
        const QList<std::pair<QString, QString>> tabs = {
            {"mediaTab", "mediaGrid"}, {"servicesTab", "serviceRows"}, {"songsTab", "songList"}};
        for (const auto &[tab, page] : tabs) {
            click(window, item(window, tab));
            for (const auto &[otherTab, otherPage] : tabs)
                QTRY_COMPARE(shown(window, otherPage), otherTab == tab);
            // The media tab also has rows for its kinds, playlists, views (#575) and import.
            const qreal least = page == "mediaGrid" ? 0.65 : 0.7;
            QVERIFY2(item(window, page)->height() > least * column, qPrintable(page));
        }
    }

    // #263: clicking a service shows its items in the column. "‹ Services" returns to the list
    // and leaves the service open, because "Add to service" adds to it.
    void aClickOnAServiceDrillsInAndBackGoesToTheList()
    {
        QVERIFY(m_services->createService("Easter"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QQuickWindow *window = activeOperatorWindow();
        QTRY_VERIFY(shown(window, "serviceItems"));   // the service open at startup
        QVERIFY(!shown(window, "serviceRows"));
        QCOMPARE(item(window, "drillTitle")->property("text").toString(), QStringLiteral("Christmas"));

        click(window, item(window, "drillBack"));
        QTRY_VERIFY(shown(window, "serviceRows"));
        QVERIFY(!shown(window, "serviceItems"));
        QCOMPARE(m_services->openId(), christmas);

        click(window, serviceRow(window, easter));
        QTRY_VERIFY(shown(window, "serviceItems"));
        QCOMPARE(m_services->openId(), easter);
        QCOMPARE(item(window, "drillTitle")->property("text").toString(), QStringLiteral("Easter"));

        // Clicking the open service's row also shows its items, though no service is opened.
        click(window, item(window, "drillBack"));
        QTRY_VERIFY(shown(window, "serviceRows"));
        click(window, serviceRow(window, easter));
        QTRY_VERIFY(shown(window, "serviceItems"));

        // The header's "…" button opens the open service's menu.
        QObject *menu = window->findChild<QObject *>("serviceMenu");
        click(window, item(window, "drillMenu"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("serviceId").toString(), easter);
    }

    // #263: returning to the open service by its row shows it as the operator left it, as the
    // live dot does. The service isn't reopened, because reopening would clear the selection.
    void theOpenServicesRowKeepsItsSelection()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        click(window, item(window, "serviceItem1"));
        QCOMPARE(m_services->selectedIndex(), 1);

        click(window, serviceRow(window, m_services->openId()));
        QTRY_VERIFY(shown(window, "serviceItems"));
        QCOMPARE(m_services->selectedIndex(), 1);
    }

    // #265: a selected row in the sidebar has a 2px accent bar at its left edge. A live service item
    // has the 3px live bar there instead, whether or not it's selected.
    void aSelectedSidebarRowHasTheAccentBar()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        click(window, item(window, "serviceItem1"));
        QTRY_VERIFY(edgeBarIs(item(window, "serviceItem1"), 2, "accent"));
        QVERIFY(!edgeBar(item(window, "serviceItem3")));

        QVERIFY(m_services->goLive(1));
        QTRY_VERIFY(edgeBarIs(item(window, "serviceItem1"), 3, "live"));
        click(window, item(window, "serviceItem3"));
        QTRY_VERIFY(edgeBarIs(item(window, "serviceItem3"), 2, "accent"));
        QVERIFY(edgeBarIs(item(window, "serviceItem1"), 3, "live"));

        click(window, item(window, "drillBack"));
        QTRY_VERIFY(shown(window, "serviceRows"));
        QVERIFY(edgeBarIs(serviceRow(window, m_services->openId()), 2, "accent"));
        // A disabled row, as when the library can't open, is muted like a disabled control.
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QQuickItem *row = serviceRow(window, m_services->openId());
        row->setEnabled(false);
        QCOMPARE(row->opacity(), theme->property("disabledOpacity").toReal());
        row->setEnabled(true);

        click(window, item(window, "songsTab"));
        QTRY_VERIFY(shown(window, "songList"));
        click(window, item(window, "librarySong0"));
        QTRY_VERIFY(edgeBarIs(item(window, "librarySong0"), 2, "accent"));
        QVERIFY(!edgeBar(item(window, "librarySong1")));
    }

    // #577: the live item's bar and icon, and its service's badge, match the mark in Show.
    void theLiveItemAndServiceFollowClearsAndCovers()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_services->goLive(1));
        QTRY_VERIFY(edgeBarIs(item(window, "serviceItem1"), 3, "live"));
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const auto iconColor = [&] { return item(window, "itemIcon1")->property("color").value<QColor>(); };
        QCOMPARE(iconColor(), theme->property("live").value<QColor>());

        m_live->clearText();
        QVERIFY(edgeBarIs(item(window, "serviceItem1"), 3, "offScreen"));
        QCOMPARE(iconColor(), theme->property("offScreen").value<QColor>());

        click(window, item(window, "drillBack"));
        QTRY_VERIFY(shown(window, "serviceRows"));
        QQuickItem *badge = findItem(serviceRow(window, m_services->openId()), "serviceLiveBadge");
        QVERIFY(badge && badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("CLEARED"));
        QVERIFY(!badge->property("filled").toBool());
        m_live->goToBlack();
        QCOMPARE(badge->property("text").toString(), QStringLiteral("BLACK"));
        m_live->goToSlide(0);
        QCOMPARE(badge->property("text").toString(), QStringLiteral("LIVE"));
    }

    // #263: switching to other tabs leaves the Services tab unchanged, so returning to it shows
    // the service.
    void theServicesTabRemembersItsService()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QTRY_VERIFY(shown(window, "serviceItems"));
        click(window, item(window, "songsTab"));
        QTRY_VERIFY(shown(window, "songList"));
        QVERIFY(!shown(window, "serviceItems"));
        click(window, item(window, "servicesTab"));
        QTRY_VERIFY(shown(window, "serviceItems"));

        click(window, item(window, "drillBack"));
        click(window, item(window, "mediaTab"));
        click(window, item(window, "servicesTab"));
        QTRY_VERIFY(shown(window, "serviceRows"));
    }

    // #263: a service opened from anywhere, such as New service, an import or the row menu,
    // fills the column. An edit to the open service doesn't switch the operator away from
    // another tab.
    void openingAServiceDrillsInButAnEditDoesnt()
    {
        QQuickWindow *window = activeOperatorWindow();
        QTRY_VERIFY(shown(window, "songList"));   // nothing open at startup
        QVERIFY(m_services->createService("Easter"));
        const QString easter = m_services->openId();
        QTRY_VERIFY(shown(window, "serviceItems"));

        click(window, item(window, "songsTab"));
        QTRY_VERIFY(shown(window, "songList"));
        QVERIFY(m_services->addHeader(easter, "Welcome"));
        QTest::qWait(50);
        QVERIFY(shown(window, "songList"));

        QVERIFY(m_services->createService("Christmas"));
        QTRY_VERIFY(shown(window, "serviceItems"));
        click(window, item(window, "mediaTab"));
        QVERIFY(m_services->openService(easter));
        QTRY_VERIFY(shown(window, "serviceItems"));

        // Once the service is deleted, the column shows the list instead.
        QVERIFY(m_services->removeService(easter));
        QTRY_VERIFY(shown(window, "serviceRows"));
        QVERIFY(!shown(window, "serviceItems"));
    }

    // #263: while a service is live and the column isn't showing its items, the Services tab
    // indicates it. One click on the tab shows the live service again.
    void theServicesTabShowsAServiceIsLiveAndLeadsBackToIt()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->createService("Easter"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *marker = item(window, "goToLiveService");
        QTRY_VERIFY(shown(window, "serviceItems"));
        click(window, item(window, "songsTab"));
        QTest::qWait(50);
        QVERIFY(!marker->isVisible());   // nothing live

        click(window, item(window, "servicesTab"));
        QVERIFY(m_services->goLive(0, 0));   // Easter's song
        QTest::qWait(50);
        QVERIFY(!marker->isVisible());   // its items are showing
        click(window, item(window, "songsTab"));
        QTRY_VERIFY(marker->isVisible());
        click(window, item(window, "mediaTab"));
        QVERIFY(marker->isVisible());
        click(window, item(window, "servicesTab"));
        QTRY_VERIFY(!marker->isVisible());
        click(window, item(window, "drillBack"));
        QTRY_VERIFY(marker->isVisible());   // the list

        click(window, serviceRow(window, christmas));
        QTRY_VERIFY(shown(window, "serviceItems"));
        QVERIFY(marker->isVisible());   // another service
        click(window, item(window, "songsTab"));
        click(window, marker);
        QCOMPARE(m_services->openId(), easter);
        QTRY_VERIFY(shown(window, "serviceItems"));
        QVERIFY(!marker->isVisible());

        // If the live service is open but another tab is showing, it returns unchanged.
        m_services->select(0);
        click(window, item(window, "songsTab"));
        QTRY_VERIFY(marker->isVisible());
        click(window, marker);
        QTRY_VERIFY(shown(window, "serviceItems"));
        QCOMPARE(m_services->selectedIndex(), 0);

        // Once the live service is deleted, there's no live service to lead back to.
        click(window, item(window, "songsTab"));
        QTRY_VERIFY(marker->isVisible());
        QVERIFY(m_services->removeService(easter));
        QTRY_VERIFY(!marker->isVisible());
    }

    // #495, #574: When It Ends in a video tile's menu saves the end action on the asset. Videos don't
    // import offscreen, so the test opens the menu on an image's tile and points it at a video row saved
    // directly.
    void whenItEndsInTheMediaTileMenuSavesTheChoice()
    {
        const QString cross = importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        MediaAsset video;
        video.contentHash = QString(64, 'b');
        video.file = mediaFileFor(video.contentHash, "mp4");
        video.originalName = "Countdown.mp4";
        video.kind = MediaAsset::Kind::Video;
        QVERIFY(MediaStore(*m_songs->library()).save(video).ok);
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QObject *menu = window->findChild<QObject *>("mediaTileMenu");
        QObject *atEnd = window->findChild<QObject *>("mediaAtEnd");
        QObject *staysUp = window->findChild<QObject *>("mediaStaysUp");
        QVERIFY(menu && atEnd && staysUp);
        click(window, item(window, "mediaTab"));
        rightClick(window, mediaTile(window, cross));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(!submenuItem(menu, atEnd)->isVisible());   // an image has no end
        QVERIFY(submenuItem(menu, staysUp)->isVisible());
        menu->setProperty("file", QVariantMap{{"id", video.id.toString(QUuid::WithoutBraces)}, {"kind", "video"},
                                              {"atEnd", "loop"}, {"scaling", "default"}});
        QVERIFY(submenuItem(menu, atEnd)->isVisible());
        QVERIFY(!submenuItem(menu, staysUp)->isVisible());
        QVERIFY(QMetaObject::invokeMethod(atEnd, "open"));
        QTRY_VERIFY(atEnd->property("opened").toBool());
        QVERIFY(popupItem(atEnd, "mediaAtEnd_loop")->property("chosen").toBool());
        QVERIFY(!popupItem(atEnd, "mediaAtEnd_next")->property("chosen").toBool());
        snapshot(window, "media-tile-when-it-ends");

        QVERIFY(QMetaObject::invokeMethod(popupItem(atEnd, "mediaAtEnd_hold"), "triggered"));
        QCOMPARE(media->asset(video.id.toString()).value("atEnd"), QVariant("hold"));
        QVERIFY(QMetaObject::invokeMethod(popupItem(atEnd, "mediaAtEnd_next"), "triggered"));
        QCOMPARE(media->asset(video.id.toString()).value("atEnd"), QVariant("next"));
    }

    // #574: Stays Up in a still's menu saves its length. If the menu doesn't offer the current length, it
    // lists and checks that length too. Other… opens the length dialog with that length.
    void staysUpInTheMediaTileMenuSavesTheLength()
    {
        const QString cross = importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QObject *menu = window->findChild<QObject *>("mediaTileMenu");
        QObject *staysUp = window->findChild<QObject *>("mediaStaysUp");
        QObject *dialog = window->findChild<QObject *>("stillLengthDialog");
        QVERIFY(menu && staysUp && dialog);
        const auto open = [&] {
            rightClick(window, mediaTile(window, cross));
            return QTest::qWaitFor([&] { return menu->property("opened").toBool(); })
                   && QMetaObject::invokeMethod(staysUp, "open")
                   && QTest::qWaitFor([&] { return staysUp->property("opened").toBool(); });
        };
        click(window, item(window, "mediaTab"));
        QVERIFY(open());
        QVERIFY(popupItem(staysUp, "mediaStaysUp_none")->property("chosen").toBool());
        QVERIFY(QMetaObject::invokeMethod(popupItem(staysUp, "mediaStaysUp_10000"), "triggered"));
        QCOMPARE(media->asset(cross).value("stillMs").toInt(), 10'000);
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        QVERIFY(media->setStillMs({cross}, 42'000));
        QVERIFY(open());
        QQuickItem *own = popupItem(staysUp, "mediaStaysUp_42000");
        QVERIFY(own && own->property("chosen").toBool());
        QCOMPARE(own->property("text").toString(), QStringLiteral("0:42"));
        QQuickItem *other = popupItem(staysUp, "mediaStaysUp_other");
        QVERIFY(other);
        snapshot(window, "media-tile-stays-up");
        QVERIFY(QMetaObject::invokeMethod(other, "triggered"));
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "stillLengthSeconds")->property("value").toInt(), 42);
        snapshot(window, "still-length-one-file");
        click(window, "stillLengthReset");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(media->asset(cross).value("stillMs").toInt(), 0);
    }

    // #420: Fit in a tile's Scaling menu saves the choice on the file. The menu says what Default
    // means for that file now.
    void scalingInTheMediaTileMenuSavesTheChoice()
    {
        const QString cross = importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QObject *menu = window->findChild<QObject *>("mediaTileMenu");
        QVERIFY(menu);
        click(window, item(window, "mediaTab"));
        rightClick(window, mediaTile(window, cross));
        QTRY_VERIFY(menu->property("visible").toBool());
        QObject *scaling = window->findChild<QObject *>("mediaScaling");
        QVERIFY(scaling);
        QVERIFY(QMetaObject::invokeMethod(scaling, "open"));
        QTRY_VERIFY(scaling->property("opened").toBool());
        QQuickItem *byDefault = popupItem(scaling, "mediaScaling_default");
        QQuickItem *fit = popupItem(scaling, "mediaScaling_fit");
        QVERIFY(byDefault && fit);
        QCOMPARE(byDefault->property("text").toString(), QStringLiteral("Default (Fill)"));
        QVERIFY(byDefault->property("chosen").toBool());
        QVERIFY(!fit->property("chosen").toBool());
        snapshot(window, "media-tile-menu");

        QVERIFY(QMetaObject::invokeMethod(fit, "triggered"));
        QCOMPARE(media->asset(cross).value("scaling"), QVariant("fit"));
    }

    // The same drag still adds the file to the service. During the drag, the playlist's grid stays shown
    // beneath the service and accepts no drops there.
    void aPlaylistTileDragsIntoTheService()
    {
        const QStringList files{importImage("Cross"), importImage("Dove")};
        const QString loops = playlists()->add("Loops", files);
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QQuickItem *onto = item(window, "serviceItem1");
        const QPoint end = centre(onto);
        openPlaylist(window, loops);
        QVERIFY(findItem(mediaTile(window, files[1]), "playlistReorderDrop")->isEnabled());
        const bool sprangOpen = carryViaServicesTab(window, mediaTile(window, files[0]), end);
        QQuickItem *beneath = findMediaTile(window, files[1]);
        const bool takesDrops = beneath && findItem(beneath, "playlistReorderDrop")->isEnabled();
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        QVERIFY(sprangOpen && beneath);
        QVERIFY(!takesDrops);
        QTRY_COMPARE(m_services->items().size(), 6);
        QCOMPARE(playlists()->mediaIn(loops), files);
    }

    // #495: the loop button in the background transport changes the end action of the background on
    // screen. Videos don't decode offscreen, so here the transport row shows over a still image.
    // The save is refused, and the button's tooltip gives the reason.
    void theLoopButtonChangesTheShowingBackground()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();
        auto *player = m_engine->singletonInstance<QObject *>("Visualis.Ui", "BackgroundPlayer");
        QVERIFY(m_live->pickBackground(sunrise));
        QTRY_COMPARE(player->property("showingId").toString(), sunrise);
        QVERIFY(QQmlProperty(item(window, "backgroundTransport"), "visible").write(true));   // drops the binding
        QQuickItem *loop = item(window, "backgroundLoop");
        QVERIFY(loop->property("active").toBool());   // it loops

        click(window, loop);
        const QString tooltip = loop->property("tooltipText").toString();
        QVERIFY2(tooltip.contains("Couldn't change \"Sunrise.png\" to play once: Only a video"), qPrintable(tooltip));
    }

    // #263: right-click a song or a media file to add it after the selected item of the open
    // service. With no service open, the menu item is disabled and shows why.
    void addToServiceFromASongOrAMediaRow()
    {
        const QString countdown = importImage("Countdown");
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QObject *songMenu = window->findChild<QObject *>("songRowMenu");
        QObject *addSong = window->findChild<QObject *>("addSongToServiceMenu");
        QObject *mediaMenu = window->findChild<QObject *>("mediaTileMenu");
        QObject *addMedia = window->findChild<QObject *>("addMediaToService");
        QVERIFY(songMenu && addSong && mediaMenu && addMedia);
        m_services->select(1);
        const QString selectedSong = m_songs->selectedId();

        click(window, item(window, "songsTab"));
        QQuickItem *row = item(window, "librarySong1");
        const QString title = row->property("modelData").toMap()["title"].toString();
        QVERIFY(row->property("modelData").toMap()["id"].toString() != selectedSong);
        rightClick(window, row);
        QTRY_VERIFY(songMenu->property("visible").toBool());
        QVERIFY(addSong->property("enabled").toBool());
        QCOMPARE(addSong->property("text").toString(), QStringLiteral("Add to service"));
        QVERIFY(QMetaObject::invokeMethod(addSong, "triggered"));
        QCOMPARE(titles().value(2), title);
        QCOMPARE(m_services->selectedIndex(), 2);
        QCOMPARE(m_songs->selectedId(), selectedSong);   // the right-click didn't pick the song
        QVERIFY(QMetaObject::invokeMethod(songMenu, "close"));
        QTRY_VERIFY(!songMenu->property("visible").toBool());

        rightClick(window, mediaTile(window, countdown));
        QTRY_VERIFY(mediaMenu->property("visible").toBool());
        QVERIFY(addMedia->property("enabled").toBool());
        QCOMPARE(addMedia->property("text").toString(), QStringLiteral("Add to service"));
        QVERIFY(QMetaObject::invokeMethod(addMedia, "triggered"));
        QCOMPARE(titles().value(3), QStringLiteral("Countdown"));
        QCOMPARE(m_services->selectedIndex(), 3);
        QVERIFY(QMetaObject::invokeMethod(mediaMenu, "close"));
        QTRY_VERIFY(!mediaMenu->property("visible").toBool());

        QVERIFY(m_services->removeService(m_services->openId()));
        QCOMPARE(m_services->openId(), QString());
        const QString why = QStringLiteral("Add to service (open a service first)");
        rightClick(window, mediaTile(window, countdown));
        QTRY_VERIFY(mediaMenu->property("visible").toBool());
        QVERIFY(!addMedia->property("enabled").toBool());
        QCOMPARE(addMedia->property("text").toString(), why);
        QVERIFY(QMetaObject::invokeMethod(mediaMenu, "close"));
        QTRY_VERIFY(!mediaMenu->property("visible").toBool());
        click(window, item(window, "songsTab"));
        rightClick(window, item(window, "librarySong0"));
        QTRY_VERIFY(songMenu->property("visible").toBool());
        QVERIFY(!addSong->property("enabled").toBool());
        QCOMPARE(addSong->property("text").toString(), why);
    }

    // The Media tab also lists the library's presentations (#491). It marks a presentation that
    // no service shows, and the tile's menu adds the presentation to the open service.
    void aPresentationTilesMenuAddsItToTheService()
    {
        storeDeck("Sermon");
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QObject *menu = window->findChild<QObject *>("presentationTileMenu");
        QObject *add = window->findChild<QObject *>("addPresentationToService");
        QVERIFY(menu && add);
        m_services->select(1);

        QQuickItem *tile = presentationTile(window);
        QVERIFY(!shown(window, "mediaGrid"));
        QVERIFY(shown(window, "presentationUnused0"));
        rightClick(window, tile);
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(add->property("text").toString(), QStringLiteral("Add to service"));
        QVERIFY(QMetaObject::invokeMethod(add, "triggered"));
        QCOMPARE(m_services->items().value(2).toMap().value("title").toString(), QStringLiteral("Sermon"));
        QTRY_VERIFY(!shown(window, "presentationUnused0"));
    }

    // #430. Export… in each menu exports the item the menu was opened for, even if the selection changes
    // while the operator picks a folder.
    void aServicesMenuExportsIt()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Sunday, open
        const QString sunday = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        click(window, item(window, "servicesTab"));
        click(window, item(window, "drillBack"));
        rightClick(window, serviceRow(window, sunday));
        QTRY_VERIFY(window->findChild<QObject *>("serviceMenu")->property("visible").toBool());
        QVERIFY(chooseExport(window, "exportService"));
        QVERIFY(m_services->openId() != sunday);
        exportInto(window, "Service exported", "services/", "Sunday");
    }

    // #606. "Export Slides as Images…" in each menu exports the item the menu was opened for.
    void aServicesMenuExportsItsSlides()
    {
        // Uses one slide, because each slide takes seconds to draw on a busy Mac (#636).
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        QVERIFY(m_services->createService("Christmas"));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "servicesTab"));
        click(window, item(window, "drillBack"));
        rightClick(window, serviceRow(window, sunday));
        QTRY_VERIFY(window->findChild<QObject *>("serviceMenu")->property("visible").toBool());
        QVERIFY(chooseExport(window, "exportServiceSlides"));
        QVERIFY(m_services->openId() != sunday);
        exportSlidesInto(window, "Visualis Slides Sunday");
    }

    void aSongsMenuExportsItsSlides()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "songsTab"));
        rightClick(window, item(window, "librarySong1"));
        QTRY_VERIFY(window->findChild<QObject *>("songRowMenu")->property("visible").toBool());
        QVERIFY(chooseExport(window, "exportSongSlides"));
        m_songs->select(songs[0]);
        exportSlidesInto(window, "Visualis Slides Song 2");
    }

    void aPresentationTilesMenuExportsItsSlides()
    {
        storeDeck("Sermon");
        QQuickWindow *window = activeOperatorWindow();
        rightClick(window, presentationTile(window));
        QTRY_VERIFY(window->findChild<QObject *>("presentationTileMenu")->property("visible").toBool());
        QVERIFY(chooseExport(window, "exportPresentationSlides"));
        exportSlidesInto(window, "Visualis Slides Sermon");
    }

    // Hide closes the dialog, and a banner shows the export. OK dismisses a result with nothing missing. A result
    // with something missing stays until the operator has seen the report. The live keys work during the report.
    void aHiddenExportOfSlidesShowsInABanner()
    {
        const QUuid id = QUuid::fromString(makeSongs({"Song 1"})[0]);
        QQuickWindow *window = activeOperatorWindow();
        auto *exporter = m_engine->singletonInstance<SlideExporter *>("Visualis.Ui", "SlideExporter");
        const auto release = std::make_shared<std::atomic_bool>(false);
        exporter->setBeforeExport(waitFor(release));
        const auto unhook = qScopeGuard([exporter] { exporter->setBeforeExport({}); });
        click(window, item(window, "songsTab"));
        QObject *dialog = window->findChild<QObject *>("slideExportDialog");
        QObject *banner = window->findChild<QObject *>("slideExportBanner");
        QObject *ok = banner->findChild<QObject *>("exportOk");
        QTemporaryDir out;
        const auto exportHidden = [&] {
            *release = false;
            rightClick(window, item(window, "librarySong0"));
            QTRY_VERIFY(window->findChild<QObject *>("songRowMenu")->property("visible").toBool());
            QVERIFY(chooseExport(window, "exportSongSlides"));
            QObject *folder = window->findChild<QObject *>("exportItemFolderDialog");
            QVERIFY(folder->setProperty("selectedFolder", QUrl::fromLocalFile(out.path())));
            QVERIFY(QMetaObject::invokeMethod(folder, "accept"));
            QTRY_VERIFY(dialog->property("opened").toBool());
            QVERIFY(QMetaObject::invokeMethod(dialog->findChild<QObject *>("hideExport"), "clicked"));
            QTRY_VERIFY(!dialog->property("visible").toBool());
            QVERIFY(!window->property("dialogOpen").toBool());
            QTRY_VERIFY(banner->property("visible").toBool());
            QVERIFY(exporter->running());
            QVERIFY2(banner->property("text").toString().startsWith("Exporting the song's slides: "),
                     qPrintable(banner->property("text").toString()));
            QVERIFY(!ok->property("visible").toBool());
            *release = true;
            QTRY_COMPARE_WITH_TIMEOUT(exporter->status(), SlideExporter::Status::Done, 30'000);
        };

        exportHidden();
        QTRY_COMPARE(banner->property("text").toString(), QString("Slides exported."));
        QCOMPARE(banner->property("tone").toString(), QString("neutral"));
        QVERIFY(QMetaObject::invokeMethod(ok, "clicked"));
        QTRY_VERIFY(!banner->property("visible").toBool());

        Song song = *m_songs->loadSong(id);
        song.defaultBackground = BackgroundRef::media(QUuid::createUuid());   // not in the library
        QVERIFY(SongStore(*m_songs->library()).saveAlone(song, Library::Transaction::Lock::Wait).ok);
        exportHidden();
        QTRY_COMPARE(banner->property("text").toString(),
                     QString("Slides exported, but some things aren't in the pictures. See Details."));
        QCOMPARE(banner->property("tone").toString(), QString("warning"));
        QVERIFY(!ok->property("visible").toBool());
        // If nobody has read the last report, exporting again shows that report, not the folder dialog.
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("exportSongSlides"), "triggered"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!window->findChild<QObject *>("exportItemFolderDialog")->property("visible").toBool());
        QVERIFY(!banner->property("visible").toBool());
        QVERIFY(window->property("liveKeysEnabled").toBool());
    }

    // The first Esc hides the running export's dialog, as it closes any dialog, so the second one clears.
    void escHidesARunningExportOfSlidesAndThenClears()
    {
        const Song song = *m_songs->loadSong(QUuid::fromString(makeSongs({"Song 1"})[0]));
        QQuickWindow *window = activeOperatorWindow();
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        live->show(liveSong(song, {}, m_songs->templates(), {}), 0);
        auto *exporter = m_engine->singletonInstance<SlideExporter *>("Visualis.Ui", "SlideExporter");
        exporter->setBeforeExport(waitFor());
        const auto unhook = qScopeGuard([exporter] {
            exporter->cancel();
            exporter->setBeforeExport({});
        });
        click(window, item(window, "songsTab"));
        rightClick(window, item(window, "librarySong0"));
        QTRY_VERIFY(window->findChild<QObject *>("songRowMenu")->property("visible").toBool());
        QVERIFY(chooseExport(window, "exportSongSlides"));
        QTemporaryDir out;
        QObject *folder = window->findChild<QObject *>("exportItemFolderDialog");
        QVERIFY(folder->setProperty("selectedFolder", QUrl::fromLocalFile(out.path())));
        QVERIFY(QMetaObject::invokeMethod(folder, "accept"));
        QObject *dialog = window->findChild<QObject *>("slideExportDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(exporter->running());
        QVERIFY(window->findChild<QObject *>("slideExportBanner")->property("visible").toBool());
        QVERIFY(!live->textCleared());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(live->textCleared());
    }

    void aSongsMenuExportsIt()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "songsTab"));
        rightClick(window, item(window, "librarySong1"));
        QTRY_VERIFY(window->findChild<QObject *>("songRowMenu")->property("visible").toBool());
        QVERIFY(chooseExport(window, "exportSong"));
        m_songs->select(songs[0]);
        exportInto(window, "Song exported", "songs/", "Song 2");
    }

    // #432. Print… in each menu prints the item the menu was opened for, even if the selection changes while
    // the dialog is open.
    void aServicesMenuPrintsIt()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Sunday, open
        const QString sunday = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        click(window, item(window, "servicesTab"));
        click(window, item(window, "drillBack"));
        rightClick(window, serviceRow(window, sunday));
        QTRY_VERIFY(window->findChild<QObject *>("serviceMenu")->property("visible").toBool());
        QVERIFY(m_services->openId() != sunday);
        printFrom(window, "printService", "Sunday", true);
    }

    void aSongsMenuPrintsIt()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "songsTab"));
        rightClick(window, item(window, "librarySong1"));
        QTRY_VERIFY(window->findChild<QObject *>("songRowMenu")->property("visible").toBool());
        printFrom(window, "printSong", "Song 2", false, [&] { m_songs->select(songs[0]); });
    }

    void aPresentationTilesMenuExportsIt()
    {
        storeDeck("Sermon");
        QQuickWindow *window = activeOperatorWindow();
        rightClick(window, presentationTile(window));
        QTRY_VERIFY(window->findChild<QObject *>("presentationTileMenu")->property("visible").toBool());
        QVERIFY(chooseExport(window, "exportPresentation"));
        exportInto(window, "Presentation exported", "presentations/", "Sermon");
    }

    void aPresentationTileDragsIntoTheService()
    {
        storeDeck("Sermon");
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *onto = item(window, "serviceItem1");
        const QPoint end = onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint();

        dragViaServicesTab(window, presentationTile(window), end);
        QTRY_COMPARE(m_services->items().size(), 6);
        QCOMPARE(m_services->items().value(2).toMap().value("title").toString(), QStringLiteral("Sermon"));
    }

    void deletingAPresentationFromItsMenuAsksFirst()
    {
        storeDeck("Sermon");
        QQuickWindow *window = serviceOperatorWindow();
        QObject *menu = window->findChild<QObject *>("presentationTileMenu");
        QObject *remove = window->findChild<QObject *>("deletePresentation");
        QObject *dialog = window->findChild<QObject *>("presentationDeleteDialog");
        QVERIFY(menu && remove && dialog);

        rightClick(window, presentationTile(window));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(remove, "triggered"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Delete \"Sermon\"?"));
        QCOMPARE(presentations()->presentations().size(), 1);   // nothing gone while it asks
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(presentations()->presentations().isEmpty());
    }

    // #609. A failed read must not look as if nothing uses the presentation. Delete still works.
    void thePresentationDeleteDialogSaysWhenItCouldntCheck()
    {
        storeDeck("Sermon");
        QQuickWindow *window = serviceOperatorWindow();
        const QString id = presentations()->presentations().value(0).toMap().value("id").toString();
        QVERIFY(UnreadableTable(m_songs->library()->database(), "service").hide());
        QObject *dialog = window->findChild<QObject *>("presentationDeleteDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, id), Q_ARG(QString, "Sermon")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        const auto *text = dialog->property("contentItem").value<QQuickItem *>();
        QCOMPARE(text->property("text").toString(),
                 QStringLiteral("Visualis couldn't check what uses it. If something does, nothing will show in its place."));
        QCOMPARE(text->property("tone").toString(), QStringLiteral("danger"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!PresentationStore(*m_songs->library()).load(QUuid::fromString(id)));
    }

    void deleteUnusedAsksFirst()
    {
        storeDeck("Old");
        storeDeck("Older");
        QQuickWindow *window = serviceOperatorWindow();
        QObject *dialog = window->findChild<QObject *>("deleteUnusedDialog");
        QVERIFY(dialog);
        presentationTile(window);
        QQuickItem *button = item(window, "deleteUnusedPresentations");
        QCOMPARE(button->property("text").toString(), QStringLiteral("Delete unused (2)…"));

        click(window, button);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Delete 2 unused presentations?"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(presentations()->presentations().isEmpty());
        QVERIFY(!button->isEnabled());
    }

    // Delete removes the clicked service item, once (#557). It asks first when the item is live, as the
    // item's menu does. It leaves the item alone while the items are off screen, while the operator
    // types, or while a dialog or menu is open.
    void theDeleteKeyRemovesTheServiceItemClicked()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        const auto count = [&] { return m_services->items().size(); };
        m_services->select(1);   // selected, not clicked
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(count(), 5);

        click(window, item(window, "serviceItem1"));
        click(window, item(window, "songsTab"));
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(count(), 5);
        click(window, item(window, "servicesTab"));
        QTRY_VERIFY(shown(window, "serviceItem1"));
        click(window, item(window, "serviceItem1"));
        QQuickItem *filter = item(window, "songSearch");
        filter->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(count(), 5);
        QTest::keyClick(window, Qt::Key_Escape);   // out of the field
        QVERIFY(!filter->hasActiveFocus());

        for (const char *name : {"deleteUnusedDialog", "songImportMenu"}) {   // opened without a click
            auto *popup = window->findChild<QObject *>(name);
            QVERIFY2(popup && QMetaObject::invokeMethod(popup, "open"), name);
            QTRY_VERIFY(popup->property("opened").toBool());
            QTest::keyClick(window, Qt::Key_Delete);
            QVERIFY2(count() == 5, name);
            QVERIFY(QMetaObject::invokeMethod(popup, "close"));
            QTRY_VERIFY(!popup->property("visible").toBool());
        }

        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(count(), 4);
        QCOMPARE(m_services->items().value(1).toMap().value("title").toString(), QStringLiteral("Offering"));
        QTest::keyClick(window, Qt::Key_Backspace);   // the item now selected wasn't clicked
        QCOMPARE(count(), 4);

        auto *dialog = window->findChild<QObject *>("removeLiveItemDialog");
        QVERIFY(dialog);
        QVERIFY(m_services->goLive(0));
        click(window, item(window, "serviceItem0"));
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Remove \"Song 1\" from the service?"));
        QCOMPARE(count(), 4);
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());

        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *remove = menuEntry(window, "itemMenu", "removeServiceItem");
        const auto removeWithMenu = [&](const QString &row) {
            rightClick(window, item(window, row));
            return QTest::qWaitFor([menu] { return menu->property("opened").toBool(); })
                   && QMetaObject::invokeMethod(remove, "triggered") && QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
        };
        QVERIFY(removeWithMenu("serviceItem0"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(count(), 4);
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(count(), 3);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(removeWithMenu("serviceItem1"));
        QCOMPARE(count(), 2);
        QVERIFY(!dialog->property("visible").toBool());
    }

    // In each library list, Delete asks the same question as the item's own Delete… (#557).
    void theDeleteKeyAsksBeforeDeletingFromTheLibrary()
    {
        storeDeck("Sermon");
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = serviceOperatorWindow();
        const auto asks = [&](const char *dialogName, const QString &title) {
            auto *dialog = window->findChild<QObject *>(dialogName);
            QTest::keyClick(window, Qt::Key_Delete);
            return dialog && QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); })
                   && dialog->property("title").toString() == QStringLiteral("Delete \"%1\"?").arg(title)
                   && QMetaObject::invokeMethod(dialog, "accept")
                   && QTest::qWaitFor([dialog] { return !dialog->property("visible").toBool(); });
        };

        click(window, presentationTile(window));
        QVERIFY(asks("presentationDeleteDialog", "Sermon"));
        QTRY_VERIFY(presentations()->presentations().isEmpty());

        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        click(window, item(window, "mediaKindMedia"));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));   // a click in Show takes it live
        click(window, mediaTile(window, sunrise));
        QVERIFY(asks("mediaDeleteDialog", "Sunrise.png"));
        QTRY_VERIFY(media->assets().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));

        click(window, item(window, "songsTab"));
        QTRY_VERIFY(shown(window, "librarySong0"));
        const qsizetype songs = m_songs->songs().size();
        const QString song = m_songs->songs().value(0).toMap().value("title").toString();
        click(window, item(window, "librarySong0"));
        const QString picked = m_songs->selectedId();
        m_songs->select(m_songs->songs().value(1).toMap().value("id").toString());   // as a search result does
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!window->findChild<QObject *>("librarySongDeleteDialog")->property("visible").toBool());
        QVERIFY(m_songs->selectedId() != picked);
        click(window, item(window, "librarySong0"));
        QVERIFY(asks("librarySongDeleteDialog", song));
        QCOMPARE(m_songs->songs().size(), songs - 1);

        // A click on a service opens it and shows its items. Delete leaves the service alone there.
        // Back in the list, the service's row is the selected one.
        const qsizetype services = m_services->services().size();
        const QString title = m_services->openTitle();
        click(window, item(window, "servicesTab"));
        click(window, item(window, "drillBack"));
        QTRY_VERIFY(shown(window, "serviceRow0"));
        click(window, item(window, "serviceRow0"));
        QTRY_VERIFY(shown(window, "serviceItems"));
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!window->findChild<QObject *>("deleteServiceDialog")->property("visible").toBool());
        click(window, item(window, "drillBack"));
        QTRY_VERIFY(shown(window, "serviceRow0"));
        QVERIFY(asks("deleteServiceDialog", title));
        QCOMPARE(m_services->services().size(), services - 1);
    }

    // "Add song" now opens a picker to choose the song (#341). It used to add the library's
    // selected song, which isn't on screen while the service is. With no song selected it did
    // nothing. Otherwise it added a song the operator couldn't see.
    void theAddSongButtonPicksASongAndAddsItAfterTheSelection()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QObject *picker = window->findChild<QObject *>("songPicker");
        QVERIFY(picker);
        QQuickItem *button = item(window, "addSongToService");
        m_songs->select(QString());
        m_services->select(0);
        QTRY_VERIFY(button->isEnabled());

        click(window, button);
        QTRY_VERIFY(picker->property("visible").toBool());
        QTRY_VERIFY(item(window, "songPickerSearch")->hasActiveFocus());
        for (const char c : QByteArrayLiteral("song 3"))
            QTest::keyClick(window, c);
        QTRY_VERIFY(shown(window, "songPickerRow0") && !shown(window, "songPickerRow1"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(titles().value(1), QStringLiteral("Song 3"));
        QCOMPARE(m_services->selectedIndex(), 1);
        QCOMPARE(m_songs->search(), QString());   // the sidebar's filter didn't change

        // The picker opens with an empty search. The highlight stays on the same song when the
        // library changes. A click on a row only highlights it, and a double-click adds its song.
        click(window, button);
        QTRY_VERIFY(picker->property("visible").toBool());
        QCOMPARE(item(window, "songPickerSearch")->property("text").toString(), QString());
        QQuickItem *list = item(window, "songPickerList");
        QTRY_COMPARE(list->property("currentIndex").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(list->property("currentIndex").toInt(), 1);   // Song 2
        QVERIFY(m_songs->createFromPaste("A New Song", kLyrics));   // sorts first
        QTRY_COMPARE(list->property("currentIndex").toInt(), 2);
        QTRY_VERIFY(shown(window, "songPickerRow4"));
        QCOMPARE(item(window, "songPickerRow4")->property("modelData").toMap()["title"].toString(),
                 QStringLiteral("Song 4"));
        QQuickItem *song4 = item(window, "songPickerRow4");
        click(window, song4);
        QCOMPARE(list->property("currentIndex").toInt(), 4);
        QVERIFY(picker->property("visible").toBool());
        QCOMPARE(m_services->items().size(), 6);
        const QPoint centre = song4->mapToScene(QPointF(song4->width() / 2, song4->height() / 2)).toPoint();
        QTest::mouseDClick(window, Qt::LeftButton, {}, centre);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(titles().value(2), QStringLiteral("Song 4"));
        QCOMPARE(m_services->items().size(), 7);   // the double-click added it once

        // Add adds the highlighted song.
        click(window, button);
        QTRY_VERIFY(picker->property("visible").toBool());
        QTRY_COMPARE(list->property("currentIndex").toInt(), 0);   // A New Song
        click(window, item(window, "songPickerAdd"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(titles().value(3), QStringLiteral("A New Song"));

        // The picker closes when another service opens (as a library switch can do) or the
        // service closes, so a song can't go into a service it wasn't opened for.
        click(window, button);
        QTRY_VERIFY(picker->property("visible").toBool());
        const QString sunday = m_services->openId();
        QVERIFY(m_services->createService("Evening"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(m_services->openService(sunday));
        click(window, button);
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(m_services->removeService(m_services->openId()));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(!button->isEnabled());
    }

    // The item menu's Planned length… (#562) opens on the length in effect. It saves a number still
    // being typed, and it stays open when it can't save. If the length is saved unchanged, the item
    // still follows Planning Center. tst_serviceedits has the setter's cases.
    void theItemMenuSetsAPlannedLength()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        ServiceStore store(*m_songs->library());
        Service imported = *store.load(QUuid::fromString(sunday));
        imported.items[0].importSnapshot = {{"lengthSeconds", 300}};
        QVERIFY(store.save(imported).ok);
        QVERIFY(m_services->openService(sunday));
        QQuickWindow *window = activeOperatorWindow();
        QObject *menu = window->findChild<QObject *>("itemMenu");
        QObject *entry = menuEntry(window, "itemMenu", "itemPlannedLength");
        QObject *dialog = window->findChild<QObject *>("plannedLengthDialog");
        QVERIFY(menu && entry && dialog);
        const auto planned = [this] { return m_services->items()[0].toMap().value("ownPlannedSeconds").toInt(); };
        const auto open = [&] {
            rightClick(window, item(window, "serviceItem0"));
            return QTest::qWaitFor([menu] { return menu->property("opened").toBool(); })
                   && QMetaObject::invokeMethod(entry, "triggered") && QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); })
                   && QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); });
        };
        const auto type = [&](const char *stepper, const char *digits) {
            findItem(item(window, stepper), "valueInput")->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Backspace);   // focus selected the old number
            for (const char *c = digits; *c; ++c)
                QTest::keyClick(window, *c);
        };

        QVERIFY(open());
        QCOMPARE(item(window, "plannedLengthMinutes")->property("value").toInt(), 5);
        QCOMPARE(item(window, "plannedLengthImported")->property("text").toString(), QStringLiteral("Planning Center: 5:00"));
        QVERIFY(!item(window, "plannedLengthReset")->isEnabled());
        click(window, "plannedLengthSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(planned(), 0);

        QVERIFY(open());
        type("plannedLengthMinutes", "0");
        click(window, "plannedLengthSave");
        QTRY_VERIFY(item(window, "plannedLengthProblem")->isVisible());
        QVERIFY(dialog->property("visible").toBool());
        type("plannedLengthMinutes", "4");
        type("plannedLengthSeconds", "30");
        click(window, "plannedLengthSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(planned(), 270);

        QVERIFY(open());
        QCOMPARE(item(window, "plannedLengthMinutes")->property("value").toInt(), 4);
        click(window, "plannedLengthReset");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(planned(), 0);
    }

    // The service menu now opens from each row and acts on that row's service, whether or
    // not it is open (#466). Only Open changes which service the pane shows.
    void aServiceRowsMenuActsOnThatService()
    {
        QVERIFY(m_services->createService("Easter"));
        const QString easter = m_services->openId();
        ServiceStore store(*m_songs->library());
        Service imported = *store.load(QUuid::fromString(easter));
        imported.pcoPlanId = QStringLiteral("5001");   // so it can be updated from Planning Center
        QVERIFY(store.save(imported).ok);
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QQuickWindow *window = activeOperatorWindow();
        QObject *menu = window->findChild<QObject *>("serviceMenu");
        QObject *rename = window->findChild<QObject *>("renameService");
        QObject *open = window->findChild<QObject *>("openService");
        QObject *nameDialog = window->findChild<QObject *>("serviceNameDialog");
        QVERIFY(menu && rename && open && nameDialog);

        rightClick(window, serviceRow(window, easter));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("serviceId").toString(), easter);
        for (const char *name : {"openService", "renameService", "reimportService", "checkMedia", "serviceBackground",
                                 "deleteService"}) {
            QObject *entry = window->findChild<QObject *>(name);
            QVERIFY2(entry && entry->property("enabled").toBool(), name);
        }
        QVERIFY(m_services->addHeader(christmas, "Welcome"));   // the open service changes
        QTest::qWait(50);
        QVERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(rename, "triggered"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        nameDialog->findChild<QObject *>("nameField")->setProperty("text", "Easter Sunday");
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "accept"));
        QTRY_COMPARE(serviceRow(window, easter)->property("text").toString(), QStringLiteral("Easter Sunday"));
        QCOMPARE(m_services->openId(), christmas);

        // What a row's action reports shows on the Services page, under the rows.
        QTRY_VERIFY(!menu->property("visible").toBool());
        rightClick(window, serviceRow(window, easter));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("checkMedia"), "triggered"));
        QQuickItem *report = item(window, "servicesReport");
        QTRY_COMPARE(report->property("text").toString(),
                     QStringLiteral("Checked the media in \"Easter Sunday\": nothing is missing or damaged."));
        QVERIFY(report->isVisible());
        QCOMPARE(m_services->openId(), christmas);
        // The open service's row too: its banner is in the hidden service pane.
        QTRY_VERIFY(!menu->property("visible").toBool());
        rightClick(window, serviceRow(window, christmas));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("checkMedia"), "triggered"));
        QTRY_COMPARE(report->property("text").toString(),
                     QStringLiteral("Checked the media in \"Christmas\": nothing is missing or damaged."));
        QVERIFY(waitForReportLine(window, "servicesReport"));
        click(window, "servicesReportClose");   // #619
        QCOMPARE(m_services->report(), QString());
        QTRY_VERIFY(!report->isVisible());

        QTRY_VERIFY(!menu->property("visible").toBool());
        rightClick(window, serviceRow(window, easter));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(open, "triggered"));
        QCOMPARE(m_services->openId(), easter);
        QTRY_VERIFY(!menu->property("visible").toBool());
        rightClick(window, serviceRow(window, easter));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(!open->property("enabled").toBool());
        QVERIFY(rename->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));

        // Opened directly (as tst_operator's #130 tests do), the menu is the open service's.
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("serviceId").toString(), christmas);
    }

    // The + offers a blank service or a Planning Center import (#262).
    void theNewServiceButtonCreatesAndOpensAService()
    {
        QQuickWindow *window = activeOperatorWindow();
        QObject *nameDialog = window->findChild<QObject *>("serviceNameDialog");
        QObject *menu = window->findChild<QObject *>("newServiceMenu");
        QVERIFY(nameDialog && menu);
        showServiceList(window);
        click(window, item(window, "newService"));
        QTRY_VERIFY(menu->property("visible").toBool());
        for (const char *name : {"newServiceItem", "newServiceImport"}) {
            QObject *entry = window->findChild<QObject *>(name);
            QVERIFY2(entry && entry->property("menu").value<QObject *>() == menu, name);
        }
        QVERIFY(QMetaObject::invokeMethod(menuEntry(window, "newServiceMenu", "newServiceItem"), "triggered"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        nameDialog->findChild<QObject *>("nameField")->setProperty("text", "Pentecost");
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "accept"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Pentecost"));
        QTRY_VERIFY(serviceRow(window, m_services->openId())->property("isOpen").toBool());
    }

    // The sidebar badges LIVE on the row of the service whose item is on screen, even while
    // another service is open. LiveState::liveServiceId decides which service that is.
    // The test theLiveItemKeepsItsService in tst_livestate covers that decision.
    void theLiveServicesRowIsBadged()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->createService("Easter"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(!serviceRow(window, easter)->property("isLive").toBool());

        QVERIFY(m_services->goLive(0, 0));
        QTRY_VERIFY(serviceRow(window, easter)->property("isLive").toBool());
        QVERIFY(!serviceRow(window, christmas)->property("isLive").toBool());

        click(window, serviceRow(window, christmas));
        QCOMPARE(m_services->openId(), christmas);
        QTRY_VERIFY(serviceRow(window, christmas)->property("isOpen").toBool());
        QVERIFY(!serviceRow(window, easter)->property("isOpen").toBool());
        QVERIFY(serviceRow(window, easter)->property("isLive").toBool());
        QVERIFY(!serviceRow(window, christmas)->property("isLive").toBool());
    }

    // A Planning Center service has its own icon in the list (#413). Row icons keep 3:1
    // contrast (WCAG 1.4.11) with the row's fill, both when the row is idle and when it is open.
    void aServiceFromPlanningCenterIsMarked()
    {
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        Service planned;
        planned.title = QStringLiteral("Easter Sunday");
        planned.pcoPlanId = QStringLiteral("70001");
        QVERIFY(ServiceStore(*m_songs->library()).save(planned).ok);
        const QString easter = planned.id.toString(QUuid::WithoutBraces);
        m_services->serviceReimported(easter, false);
        QQuickWindow *window = activeOperatorWindow();
        const auto icon = [&](const QString &id) { return findItem(serviceRow(window, id), "sourceRowIcon"); };
        QVERIFY(icon(easter) && icon(christmas));
        QCOMPARE(icon(easter)->property("name").toString(), QStringLiteral("cloud-download"));
        QCOMPARE(icon(christmas)->property("name").toString(), QStringLiteral("list"));

        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const QColor panel = theme->property("bgPanel").value<QColor>();
        // The fill the row draws, and whether its color animation has reached its target. A
        // Behavior that hasn't seen a change since the row was made has no target: nothing
        // has animated, so the fill is final.
        const auto fill = [&] { return serviceRow(window, easter)->property("background").value<QQuickItem *>(); };
        const auto fillColor = [&] { return fill()->property("color").value<QColor>(); };
        const auto fillSettled = [&] {
            for (QObject *child : fill()->children()) {
                if (child->inherits("QQuickBehavior")) {
                    const QVariant target = child->property("targetValue");
                    return !target.isValid() || target.value<QColor>() == fillColor();
                }
            }
            return false;
        };
        const auto iconColor = [&] { return icon(easter)->property("color").value<QColor>(); };

        QTRY_VERIFY(fillSettled());
        const double rest = contrastRatio(iconColor(), over(fillColor(), panel));
        QVERIFY2(rest >= 3.0, qPrintable(QString::number(rest)));

        click(window, serviceRow(window, easter));
        QTRY_VERIFY(serviceRow(window, easter)->property("isOpen").toBool());
        QTRY_VERIFY(fillSettled());
        const double open = contrastRatio(iconColor(), over(fillColor(), panel));
        QVERIFY2(open >= 3.0, qPrintable(QString::number(open)));
    }

    // Signed out, importing says to sign in first and offers Settings at the Planning Center
    // tab, never failing silently (#262). The prompt holds the keys like any dialog.
    void signedOutImportAsksToSignInFirst()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *menu = window->findChild<QObject *>("newServiceMenu");
        QObject *prompt = window->findChild<QObject *>("signInFirstDialog");
        QObject *picker = window->findChild<QObject *>("servicePlanPicker");
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(menu && prompt && picker && settings);
        QObject *tabs = settings->findChild<QObject *>("settingsTabs");
        tabs->setProperty("currentIndex", 1);   // Bibles, so opening must switch it

        showServiceList(window);
        click(window, item(window, "newService"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(menuEntry(window, "newServiceMenu", "newServiceImport"), "triggered"));
        QTRY_VERIFY(prompt->property("visible").toBool());
        QVERIFY(!picker->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 0);

        QVERIFY(QMetaObject::invokeMethod(prompt, "accept"));
        QTRY_VERIFY(!prompt->property("visible").toBool());
        QTRY_VERIFY(settings->isVisible());
        QCOMPARE(tabs->property("currentIndex").toInt(), 0);
        QVERIFY(!picker->property("visible").toBool());
        settings->close();
    }

    // A library that couldn't open can't keep an imported service, so the import entries are
    // off with the + (#282). The library's error says why.
    void importIsOffWhileTheLibraryCantOpen()
    {
        QQuickWindow *window = activeOperatorWindow();
        QObject *action = window->findChild<QObject *>("importFromPlanningCenterAction");
        QObject *rowEntry = window->findChild<QObject *>("importFromPlanningCenter");
        QObject *importEntry = menuEntry(window, "newServiceMenu", "newServiceImport");
        QVERIFY(action && rowEntry && importEntry);
        QVERIFY(action->property("enabled").toBool());
        QVERIFY(rowEntry->property("enabled").toBool());
        QVERIFY(importEntry->property("enabled").toBool());

        QFile file(m_dir.filePath("not-a-folder"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QVERIFY(!m_songs->openLibrary(file.fileName()));
        QVERIFY(!m_songs->error().isEmpty());
        QTRY_VERIFY(!item(window, "newService")->isEnabled());
        QVERIFY(!action->property("enabled").toBool());
        QVERIFY(!rowEntry->property("enabled").toBool());
        QVERIFY(!importEntry->property("enabled").toBool());
    }

    // The Import… buttons on the Songs and Media tabs open their menu of import sources (#281).
    void eachImportButtonOpensItsSources()
    {
        QQuickWindow *window = activeOperatorWindow();
        const struct {
            const char *tab, *button, *menu;
            QStringList sources;
        } panes[] = {
            {"songsTab", "songImportButton", "songImportMenu",
             {"ProPresenter songs (folder of .pro files)…", "Visualis song exports (folder)…"}},
            {"mediaTab", "mediaImportButton", "mediaImportMenu", {"Images and videos…", "Folder…"}},
        };
        for (const auto &pane : panes) {
            click(window, pane.tab);
            QObject *menu = window->findChild<QObject *>(pane.menu);
            QVERIFY(menu);
            click(window, pane.button);
            QTRY_VERIFY2(menu->property("opened").toBool(), pane.menu);
            QStringList sources;
            for (int i = 0; i < menu->property("count").toInt(); ++i) {
                QQuickItem *entry = nullptr;
                QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i)));
                if (entry)
                    sources << entry->property("text").toString();
            }
            QCOMPARE(sources, pane.sources);
            QVERIFY(QMetaObject::invokeMethod(menu, "close"));
            QTRY_VERIFY(!menu->property("visible").toBool());
        }
    }

    // Every sidebar menu shows its labels in full. The menus used to cut off
    // "Import from Planning Center…" and other labels (#281).
    void noSidebarMenuLabelIsCutOff()
    {
        QQuickWindow *window = serviceOperatorWindow();
        m_services->select(0);
        QStringList cutOff;
        int labels = 0;
        // Opens `menu` and checks its labels, then checks its submenus, which open only from `menu`.
        std::function<void(QObject *)> check = [&](QObject *menu) {
            QVERIFY(QMetaObject::invokeMethod(menu, "open"));
            QTRY_VERIFY2(menu->property("opened").toBool(), qPrintable(menu->objectName()));
            for (int i = 0; i < menu->property("count").toInt(); ++i) {
                QQuickItem *entry = nullptr;
                QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i)));
                for (QQuickItem *text : entry ? entry->findChildren<QQuickItem *>() : QList<QQuickItem *>()) {
                    if (!text->inherits("QQuickText"))
                        continue;
                    ++labels;
                    if (text->property("truncated").toBool())
                        cutOff << menu->objectName() + ": " + text->property("text").toString();
                }
            }
            for (QObject *submenu : menu->findChildren<QObject *>(Qt::FindDirectChildrenOnly)) {
                if (submenu->inherits("QQuickMenu"))
                    check(submenu);
            }
            QVERIFY(QMetaObject::invokeMethod(menu, "close"));
            QTRY_VERIFY(!menu->property("visible").toBool());
        };
        for (QObject *menu : sidebarMenus(window)) {
            check(menu);
            if (QTest::currentTestFailed())
                return;
        }
        QVERIFY2(cutOff.isEmpty(), qPrintable(cutOff.join("; ")));
        QVERIFY2(labels >= 30, "the search missed the known menu labels");
    }

    // While any sidebar menu is open, Main ignores the output keys. Esc closes the menu and doesn't
    // clear the screen (#282 review, #283). The test finds the menus instead of listing them, so it
    // also checks a new menu. A submenu opens only over its parent menu, which already blocks the
    // keys.
    void everySidebarMenuHoldsTheKeys()
    {
        QQuickWindow *window = liveOperatorWindow();   // a 3-slide song live at slide 0
        const QList<QObject *> menus = sidebarMenus(window);
        QVERIFY2(menus.size() >= 9, "the search missed the known sidebar menus");

        for (QObject *menu : menus) {
            const QString failure = popupHoldsTheKeys(window, menu);
            QVERIFY2(failure.isEmpty(), qPrintable(menu->objectName() + ": " + failure));
        }
    }

    // The sidebar is hidden in Edit, but File > Import still asks and still holds the keys.
    // While another dialog is up, the File entry is off, so no second dialog opens over it.
    void fileImportWorksInEditAndWaitsForOtherDialogs()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *action = window->findChild<QObject *>("importFromPlanningCenterAction");
        QObject *prompt = window->findChild<QObject *>("signInFirstDialog");
        QObject *nameDialog = window->findChild<QObject *>("serviceNameDialog");
        QVERIFY(action && prompt && nameDialog);

        QVERIFY(QMetaObject::invokeMethod(menuEntry(window, "newServiceMenu", "newServiceItem"), "triggered"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        QTRY_VERIFY(!action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "reject"));
        QTRY_VERIFY(action->property("enabled").toBool());

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "edit")));
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QVERIFY(!item(window, "sidebar")->isVisible());
        QVERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));   // which, unlike triggered, needs enabled
        QTRY_VERIFY(prompt->property("visible").toBool());
        QVERIFY(window->property("dialogOpen").toBool());
        QVERIFY(QMetaObject::invokeMethod(prompt, "reject"));
        QTRY_VERIFY(!prompt->property("visible").toBool());
    }

    // Signed in, every import entry opens the plan picker (#262): the + menu, the File menu and
    // the service rows' menu. The picker stops the keys driving the output while it's up, as
    // every dialog does.
    void signedInEveryImportEntryOpensThePlanPicker()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *pco = m_engine->singletonInstance<PlanningCenter *>("Visualis.Ui", "PlanningCenter");
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
        visualis::testing::FakePlanningCenter server;
        server.onBody("/services/v2/", R"({"data":{"type":"Organization","id":"1","attributes":{"name":"Test Church"}}})");
        pco->setBaseUrl(server.url());
        const auto signOut = signOutAtEnd(pco);
        pco->signIn("an app id", "a secret");
        QTRY_VERIFY2_WITH_TIMEOUT(pco->signedIn(), qPrintable(pco->status()), 10000);

        QObject *prompt = window->findChild<QObject *>("signInFirstDialog");
        QObject *picker = window->findChild<QObject *>("servicePlanPicker");
        QVERIFY(prompt && picker);
        for (const char *name : {"newServiceImport", "importFromPlanningCenterAction", "importFromPlanningCenter"}) {
            QObject *entry = window->findChild<QObject *>(name);
            QVERIFY2(entry, name);
            QVERIFY(QMetaObject::invokeMethod(entry, "triggered"));
            QTRY_VERIFY2(picker->property("visible").toBool(), name);
            QVERIFY2(!prompt->property("visible").toBool(), name);
            QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
            QTRY_VERIFY(!picker->property("visible").toBool());
        }

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("importFromPlanningCenter"), "triggered"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Just after launch, or while macOS asks about Keychain access, the saved sign-in hasn't
    // been read yet. Importing then says it's checking instead of "sign in first". It continues
    // to the picker once the read finds the sign-in (#284). The checking dialog holds the
    // output keys like any other dialog.
    void importWaitsForTheSignInCheck()
    {
        HeldSignInCheck check;
        QQuickWindow *window = liveOperatorWindow();
        auto *pco = m_engine->singletonInstance<PlanningCenter *>("Visualis.Ui", "PlanningCenter");
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
        QVERIFY(check.saveSignIn());
        visualis::testing::FakePlanningCenter server;   // so the picker's requests stay local
        pco->setBaseUrl(server.url());
        QObject *checking = window->findChild<QObject *>("checkingSignInDialog");
        QObject *prompt = window->findChild<QObject *>("signInFirstDialog");
        QObject *picker = window->findChild<QObject *>("servicePlanPicker");
        QVERIFY(checking && prompt && picker);
        QVERIFY(pco->loading());

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("importFromPlanningCenter"), "triggered"));
        QTRY_VERIFY(checking->property("visible").toBool());
        QVERIFY(!prompt->property("visible").toBool());
        QVERIFY(!picker->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 0);

        check.release();
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(!checking->property("visible").toBool());
        QVERIFY(!prompt->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QTRY_VERIFY(!picker->property("visible").toBool());
    }

    // Update from Planning Center… waits for the check too, then updates the service. Before,
    // it said "Not signed in to Planning Center." while the read ran (#284 review).
    void updateWaitsForTheSignInCheck()
    {
        HeldSignInCheck check;
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QQuickWindow *window = activeOperatorWindow();
        auto *pco = m_engine->singletonInstance<PlanningCenter *>("Visualis.Ui", "PlanningCenter");
        auto *importer = m_engine->singletonInstance<PlanImporter *>("Visualis.Ui", "PlanImporter");
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
        QVERIFY(check.saveSignIn());
        importer->setPlanningCenter(pco);   // as main.cpp does
        importer->setSongLibrary(m_songs);
        QObject *menu = window->findChild<QObject *>("serviceMenu");
        QObject *update = window->findChild<QObject *>("reimportService");
        QObject *checking = window->findChild<QObject *>("checkingSignInDialog");
        QObject *reimport = window->findChild<QObject *>("reimportDialog");
        QVERIFY(menu && update && checking && reimport);
        // The line for another song in the plan ends with what the merge says about the operator's order (#596).
        const auto line = [&](const QString &detail) {
            QVariant text;
            QMetaObject::invokeMethod(reimport, "line", Q_RETURN_ARG(QVariant, text),
                                      Q_ARG(QVariant, (QVariantMap{{"kind", "relink"}, {"title", "Hymn"}, {"detail", detail}})));
            return text.toString();
        };
        const QString again = QStringLiteral("Hymn: Planning Center has another song here, so it needs a song again");
        QCOMPARE(line(QString()), again);
        QCOMPARE(line(QStringLiteral("Gone.")), again + QStringLiteral(". Gone."));

        menu->setProperty("forServiceId", service);
        QVERIFY(QMetaObject::invokeMethod(update, "triggered"));
        QTRY_VERIFY(checking->property("visible").toBool());
        QVERIFY(!reimport->property("visible").toBool());
        QVERIFY2(importer->status().isEmpty(), qPrintable(importer->status()));

        check.release();
        QTRY_VERIFY(reimport->property("visible").toBool());
        QVERIFY(!checking->property("visible").toBool());
        // A local service, so the update stops there. It ran only once the check finished.
        QCOMPARE(importer->status(), QStringLiteral("This service wasn't imported from Planning Center."));
        QVERIFY(QMetaObject::invokeMethod(reimport, "reject"));
    }

    // The check finds no saved sign-in, so the import says there is no sign-in (#284).
    void aCheckThatFindsNoSignInAsksToSignInFirst()
    {
        HeldSignInCheck check;
        QQuickWindow *window = activeOperatorWindow();
        QObject *checking = window->findChild<QObject *>("checkingSignInDialog");
        QObject *prompt = window->findChild<QObject *>("signInFirstDialog");
        QVERIFY(checking && prompt);

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("importFromPlanningCenterAction"), "triggered"));
        QTRY_VERIFY(checking->property("visible").toBool());
        check.release();
        QTRY_VERIFY(prompt->property("visible").toBool());
        QVERIFY(!checking->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(prompt, "reject"));
    }

    // Cancelling the check cancels the import. Nothing opens after the read finishes.
    void cancellingTheCheckOpensNothingLater()
    {
        HeldSignInCheck check;
        QQuickWindow *window = activeOperatorWindow();
        auto *pco = m_engine->singletonInstance<PlanningCenter *>("Visualis.Ui", "PlanningCenter");
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
        QVERIFY(check.saveSignIn());
        QObject *checking = window->findChild<QObject *>("checkingSignInDialog");
        QObject *prompt = window->findChild<QObject *>("signInFirstDialog");
        QObject *picker = window->findChild<QObject *>("servicePlanPicker");
        QVERIFY(checking && prompt && picker);

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("importFromPlanningCenter"), "triggered"));
        QTRY_VERIFY(checking->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(checking, "reject"));
        QTRY_VERIFY(!checking->property("visible").toBool());
        check.release();
        QTRY_VERIFY(!pco->loading());
        QVERIFY(pco->signedIn());
        QTest::qWait(100);
        QVERIFY(!picker->property("visible").toBool());
        QVERIFY(!prompt->property("visible").toBool());
    }

    // A header item folds the items under it, up to the next header. The state is
    // ServiceList's (#155), so Show and the sidebar fold together; rows keep their item's index.
    void collapsingAHeaderHidesItsItemsUntilTheNextHeader()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        m_services->select(4);
        QVERIFY(m_services->addHeader(m_services->openId(), "Sending"));   // item 5
        const QString offering = m_services->items()[2].toMap()["id"].toString();

        click(window, item(window, "itemCollapse2"));
        QCOMPARE(m_services->collapsed(), QStringList{offering});
        QTRY_VERIFY(!shown(window, "serviceItem3") && !shown(window, "serviceItem4"));
        QVERIFY(shown(window, "serviceItem2") && shown(window, "serviceItem5"));

        click(window, item(window, "serviceItem5"));
        QCOMPARE(m_services->selectedIndex(), 5);

        m_services->setCollapsed(offering, false);
        QTRY_VERIFY(shown(window, "serviceItem3") && shown(window, "serviceItem4"));
    }

    // Rows and items differ once a section folds: a drag moves the item it started on to
    // where the row it ended on is.
    void draggingPastAFoldedSectionMovesTheRightItem()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        m_services->select(4);
        QVERIFY(m_services->addHeader(m_services->openId(), "Sending"));   // item 5
        m_services->setCollapsed(m_services->items()[2].toMap()["id"].toString(), true);
        QTRY_VERIFY(!shown(window, "serviceItem3"));

        dragRow(window, "serviceItem5", "serviceItem0");
        QCOMPARE(titles(), (QStringList{"Sending", "Song 1", "Song 2", "Offering", "Song 3", "Song 4"}));
    }

    // Dragged down onto a folded header, an item goes where the line shows: after the
    // section, before the next header. That's in the section, so it unfolds to show it.
    void draggingDownOntoAFoldedHeaderLandsAfterItsSection()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        m_services->select(4);
        QVERIFY(m_services->addHeader(m_services->openId(), "Sending"));
        m_services->setCollapsed(m_services->items()[2].toMap()["id"].toString(), true);
        QTRY_VERIFY(!shown(window, "serviceItem3"));

        dragRow(window, "serviceItem0", "serviceItem2");
        QCOMPARE(titles(), (QStringList{"Song 2", "Offering", "Song 3", "Song 4", "Song 1", "Sending"}));
        QVERIFY(m_services->collapsed().isEmpty());
    }

    // Dragged down with the filter hiding the item under the target, an item goes after
    // the hidden one, where the line shows (before the next row shown).
    void draggingDownPastAFilteredOutItemLandsWhereTheLineShows()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        m_services->select(1);
        QVERIFY(m_services->addText(m_services->openId(), "Notices", "Welcome"));   // after Song 2
        m_songs->setSearch("song");
        QTRY_VERIFY(!shown(window, "serviceItem2"));

        dragRow(window, "serviceItem0", "serviceItem1");
        QCOMPARE(titles(), (QStringList{"Song 2", "Notices", "Song 1", "Offering", "Song 3", "Song 4"}));
    }

    // Media dropped just below a folded header goes in before the next header, which is in
    // the folded section, so the section unfolds and the new item shows.
    void mediaDroppedBelowAFoldedSectionUnfoldsIt()
    {
        importImage("Countdown");
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        m_services->select(4);
        QVERIFY(m_services->addHeader(m_services->openId(), "Sending"));
        m_services->setCollapsed(m_services->items()[2].toMap()["id"].toString(), true);
        QTRY_VERIFY(!shown(window, "serviceItem3"));

        QQuickItem *onto = item(window, "serviceItem2");
        dragMediaTile(window, onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint());
        QTRY_COMPARE(m_services->items().size(), 7);
        QCOMPARE(titles(), (QStringList{"Song 1", "Song 2", "Offering", "Song 3", "Song 4", "Countdown", "Sending"}));
        QCOMPARE(m_live->backgroundId(), QString());   // a drag isn't a click: nothing went live
        QVERIFY(m_services->collapsed().isEmpty());
        QTRY_VERIFY(shown(window, "serviceItem5"));
    }

    // #263: songs can be dragged too. Over the Services tab, the tab switches to the open service,
    // and the song is inserted at the drop position. A drag isn't a click, so the song isn't
    // picked and the service keeps keyboard focus.
    void aSongDraggedOntoTheServicesTabLandsWhereItsDropped()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        const QString selectedSong = m_songs->selectedId();
        QQuickItem *onto = item(window, "serviceItem1");
        const QPoint end = onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint();
        click(window, item(window, "songsTab"));
        QQuickItem *row = item(window, "librarySong1");
        const QString title = row->property("modelData").toMap()["title"].toString();
        QVERIFY(row->property("modelData").toMap()["id"].toString() != selectedSong);

        dragViaServicesTab(window, row, end);
        QTRY_COMPARE(m_services->items().size(), 6);
        QCOMPARE(titles().value(2), title);
        QCOMPARE(m_services->selectedIndex(), 2);
        QCOMPARE(m_songs->selectedId(), selectedSong);
        QVERIFY(!m_services->showsLibrarySong());
    }

    // #263: a song or media file released on the Services tab itself goes in after the selected
    // item, as "Add to service" puts it, or at the end when nothing is selected.
    void aReleaseOnTheServicesTabAddsAfterTheSelection()
    {
        importImage("Countdown");
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QQuickItem *tab = item(window, "servicesTab");
        const QPoint over = tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint();
        auto releaseOnTab = [&](const char *tabName, const char *rowName) {
            click(window, item(window, tabName));
            QQuickItem *from = item(window, rowName);
            const QPoint start = from->mapToScene(QPointF(from->width() / 2, from->height() / 2)).toPoint();
            QTest::mousePress(window, Qt::LeftButton, {}, start);
            for (int step = 1; step <= 10; ++step)
                QTest::mouseMove(window, start + (over - start) * step / 10);
            // Checked after the release, so a failure leaves no button down.
            const bool sprangOpen = QTest::qWaitFor([&] { return shown(window, "serviceItems"); });
            QTest::mouseRelease(window, Qt::LeftButton, {}, over);
            QVERIFY2(sprangOpen, "the Services tab didn't spring open");
        };
        click(window, item(window, "songsTab"));
        const QString song = item(window, "librarySong1")->property("modelData").toMap()["title"].toString();

        m_services->select(0);
        releaseOnTab("songsTab", "librarySong1");
        QTRY_COMPARE(m_services->items().size(), 6);
        QCOMPARE(titles().value(1), song);
        QCOMPARE(m_services->selectedIndex(), 1);

        m_services->select(-1);
        releaseOnTab("mediaTab", "mediaTile0");
        QTRY_COMPARE(m_services->items().size(), 7);
        QCOMPARE(titles().last(), QStringLiteral("Countdown"));
        QCOMPARE(m_live->backgroundId(), QString());   // a drag isn't a click: nothing went live
    }

    // #263: in a library long enough to scroll, an upward drag from the top of the list still
    // drags the song; the list doesn't take the move to scroll.
    void aSongDragsUpOutOfAListThatCanScroll()
    {
        QStringList hymns;
        for (int i = 1; i <= 100; ++i)
            hymns << QStringLiteral("Hymn %1").arg(i, 3, 10, QLatin1Char('0'));
        makeSongs(hymns);
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QQuickItem *onto = item(window, "serviceItem1");
        const QPoint end = onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint();
        click(window, item(window, "songsTab"));
        QQuickItem *list = item(window, "songList");
        QVERIFY(list->property("contentHeight").toReal() > list->height());
        list->setProperty("contentY", 0);
        QQuickItem *row = item(window, "librarySong1");
        const QString title = row->property("modelData").toMap()["title"].toString();

        // 1px steps, as a real mouse moves, so the list sees the move cross the drag threshold.
        QQuickItem *tab = item(window, "servicesTab");
        const QPoint start = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
        const QPoint over = tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        for (int y = start.y() - 1; y >= over.y(); --y)
            QTest::mouseMove(window, QPoint(start.x(), y));
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(window, QPoint(start.x() + (over.x() - start.x()) * step / 10, over.y()));
        QCOMPARE(list->property("contentY").toReal(), 0.0);   // the list didn't scroll
        QTRY_VERIFY(shown(window, "serviceItems"));   // the tab sprang open
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(window, over + (end - over) * step / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        QTRY_COMPARE(m_services->items().size(), 6);
        QCOMPARE(titles().value(2), title);
    }

    // #263: only a release drops. A drag cancelled over the service adds nothing. Here the
    // drag is cancelled by disabling its source row.
    void aCancelledSongDragAddsNothing()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QQuickItem *onto = item(window, "serviceItem1");
        const QPoint end = onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint();
        click(window, item(window, "songsTab"));
        QPointer<QQuickItem> row = item(window, "librarySong1");

        const bool sprangOpen = carryViaServicesTab(window, row, end);
        // Uses the drag's own source row. A rebuilt row would already have ended the drag, and the next test covers that case.
        const bool kept = row;
        if (row)
            row->setEnabled(false);
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        QVERIFY2(sprangOpen, "the Services tab didn't spring open");
        QVERIFY2(kept, "the drag's source row was rebuilt");

        QTest::qWait(100);
        QCOMPARE(m_services->items().size(), 5);
        QVERIFY(!shown(window, "songList"));   // the drag let go of the Songs page
    }

    // #263: if the library reloads mid-drag (an import finishing, say), the dragged row is
    // rebuilt, and its page still stops showing beneath the service once the drag is over.
    void aDragWhoseRowIsRebuiltLetsGoOfItsPage()
    {
        importImage("Countdown");
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QQuickItem *tab = item(window, "servicesTab");
        const QPoint over = tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint();
        struct Drag { const char *tab, *row, *page; std::function<void()> rebuild; };
        for (const Drag &drag : {Drag{"mediaTab", "mediaTile0", "mediaGrid", [this] { importImage("Sunrise"); }},
                                 Drag{"songsTab", "librarySong0", "songList", [this] { makeSongs({"Song 5"}); }}}) {
            click(window, item(window, drag.tab));
            QPointer<QQuickItem> from = item(window, drag.row);
            const bool sprangOpen = carryViaServicesTab(window, from, over);
            const bool beneath = shown(window, drag.page);   // beneath the service while the drag is on
            drag.rebuild();
            const bool rebuilt = QTest::qWaitFor([&] { return !from; });
            QTest::mouseRelease(window, Qt::LeftButton, {}, over);
            QVERIFY2(sprangOpen, drag.page);
            QVERIFY2(beneath, drag.page);
            QVERIFY2(rebuilt, drag.page);
            QTRY_VERIFY2(!shown(window, drag.page), drag.page);
        }
    }

    // #303: if the library reloads while a drag is over the service's items, the reload rebuilds
    // the dragged row. The service's drop line clears at that point and is gone after the release.
    void aDragWhoseRowIsRebuiltOverTheServiceClearsItsDropLine()
    {
        importImage("Countdown");
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QQuickItem *pane = item(window, "serviceItems")->parentItem();
        QQuickItem *onto = item(window, "serviceItem1");
        const QPoint end = onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint();
        const auto dropAt = [pane] { return pane->property("libraryDropAt").toInt(); };
        struct Drag { const char *tab, *row; std::function<void()> rebuild; };
        for (const Drag &drag : {Drag{"mediaTab", "mediaTile0", [this] { importImage("Sunrise"); }},
                                 Drag{"songsTab", "librarySong0", [this] { makeSongs({"Song 5"}); }}}) {
            click(window, item(window, drag.tab));
            QPointer<QQuickItem> from = item(window, drag.row);
            const bool sprangOpen = carryViaServicesTab(window, from, end);
            const bool lineShown = QTest::qWaitFor([&] { return dropAt() >= 0; });
            drag.rebuild();
            const bool rebuilt = QTest::qWaitFor([&] { return !from; });
            const bool clearedBeforeRelease = QTest::qWaitFor([&] { return dropAt() == -1; });
            QTest::mouseRelease(window, Qt::LeftButton, {}, end);
            QVERIFY2(sprangOpen, drag.row);
            QVERIFY2(lineShown, drag.row);
            QVERIFY2(rebuilt, drag.row);
            QVERIFY2(clearedBeforeRelease, drag.row);

            QTest::qWait(100);
            QCOMPARE(dropAt(), -1);
            QCOMPARE(m_services->items().size(), 5);
        }
    }

    // #263: with no service open there's no drop target, so the tab doesn't switch.
    void aDragOverTheServicesTabWithNoServiceOpenLeavesItShut()
    {
        importImage("Countdown");
        makeSongs({"Song 1"});
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *tab = item(window, "servicesTab");
        const QPoint over = tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint();
        for (const auto &[tabName, rowName, page] : {std::tuple{"mediaTab", "mediaTile0", "mediaGrid"},
                                                     std::tuple{"songsTab", "librarySong0", "songList"}}) {
            click(window, item(window, tabName));
            QQuickItem *from = item(window, rowName);
            const QPoint start = from->mapToScene(QPointF(from->width() / 2, from->height() / 2)).toPoint();
            QTest::mousePress(window, Qt::LeftButton, {}, start);
            for (int step = 1; step <= 10; ++step)
                QTest::mouseMove(window, start + (over - start) * step / 10);
            QTest::qWait(100);
            QVERIFY2(item(window, page)->parentItem()->property("dragging").toBool(), page);   // the pane's
            QVERIFY2(shown(window, page), page);
            QVERIFY(!shown(window, "serviceRows"));
            QTest::mouseRelease(window, Qt::LeftButton, {}, over);
        }
    }

    // One filter field at the bottom of the sidebar filters what the column shows: the songs,
    // the media or the open service's items. Its placeholder names which one. The panes have no
    // search fields of their own, and the services list isn't filtered.
    void oneFilterFiltersSongsMediaAndItems()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        const QString sunrise = importImage("Sunrise");
        QVERIFY(!findItem(window->contentItem(), "mediaSearch"));
        auto *media = m_engine->singletonInstance<QObject *>("Visualis.Ui", "MediaLibrary");
        QQuickItem *filter = item(window, "songSearch");
        QTRY_VERIFY(shown(window, "serviceItem0"));   // the open service shows at startup
        QCOMPARE(filter->property("placeholderText").toString(), QStringLiteral("Filter items"));
        click(window, filter);
        QTRY_VERIFY(filter->hasActiveFocus());
        QTest::keyClick(window, '3');

        QCOMPARE(m_songs->search(), QStringLiteral("3"));
        QCOMPARE(media->property("search").toString(), QStringLiteral("3"));
        QTRY_VERIFY(!shown(window, "serviceItem0"));
        QVERIFY(shown(window, "serviceItem2") && shown(window, "serviceItem3"));   // Offering, Song 3
        QVERIFY(!shown(window, "serviceItem4"));

        click(window, item(window, "songsTab"));
        QCOMPARE(filter->property("placeholderText").toString(), QStringLiteral("Filter songs"));
        QTRY_VERIFY(shown(window, "librarySong0"));   // Song 3
        QVERIFY(!shown(window, "librarySong1"));

        click(window, item(window, "mediaTab"));
        QCOMPARE(filter->property("placeholderText").toString(), QStringLiteral("Filter media"));
        QTRY_VERIFY(!shown(window, "mediaTile0"));   // Sunrise

        showServiceList(window);
        QCOMPARE(filter->property("placeholderText").toString(),
                 QStringLiteral("Filter songs, media and items"));
        serviceRow(window, m_services->openId());   // unfiltered: it fails the test if the row is gone

        click(window, item(window, "mediaTab"));
        click(window, filter);
        QTRY_VERIFY(filter->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(m_songs->search(), QString());
        QVERIFY(mediaTile(window, sunrise));

        click(window, serviceRow(window, m_services->openId()));
        QTRY_VERIFY(shown(window, "serviceItem0") && shown(window, "serviceItem4"));

        // Items match as the library does: every word, in any order.
        click(window, filter);
        QTRY_VERIFY(filter->hasActiveFocus());
        for (const char ch : QByteArrayView("4 SONG"))
            QTest::keyClick(window, ch);
        QTRY_VERIFY(!shown(window, "serviceItem0"));
        QVERIFY(shown(window, "serviceItem4"));

        // The background picker searches the media pane's text, so it's the filter too.
        media->setProperty("search", "Song 1");
        QTRY_COMPARE(filter->property("text").toString(), QStringLiteral("Song 1"));
        QCOMPARE(m_songs->search(), QStringLiteral("Song 1"));
        QTRY_VERIFY(shown(window, "serviceItem0") && !shown(window, "serviceItem4"));
    }

    // The service's totals appear above its items, and the song count above the songs (#409).
    void theTotalsShowOverTheServiceAndTheSongs()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        QQuickItem *totals = item(window, "serviceTotals");
        QTRY_VERIFY(shown(window, "serviceTotals"));
        QCOMPARE(totals->property("text").toString(), QStringLiteral("4 items"));
        // The toolbar shows the service's name with the same count.
        QCOMPARE(item(window, "toolbarSubtitle")->property("text").toString(), QStringLiteral("4 items"));

        click(window, item(window, "songsTab"));
        QTRY_VERIFY(shown(window, "songCount"));
        QCOMPARE(item(window, "songCount")->property("text").toString(), QStringLiteral("4 songs"));
    }

    // The service's keys work regardless of what the column shows (#263). With the Songs tab
    // showing, Option+Down still moves the selected item and Return still takes it live.
    void theServiceKeysWorkWhileTheSongsTabShows()
    {
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        click(window, item(window, "serviceItem1"));
        QCOMPARE(m_services->selectedIndex(), 1);
        click(window, item(window, "songsTab"));
        QTRY_VERIFY(shown(window, "songList"));
        QVERIFY(!shown(window, "serviceItem1"));

        QTest::keyClick(window, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(titles(), (QStringList{"Song 1", "Offering", "Song 2", "Song 3", "Song 4"}));
        QCOMPARE(m_services->selectedIndex(), 2);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(m_live->itemIndex(), 2);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 2"));
        QVERIFY(shown(window, "songList"));   // neither key pulled the column back to the service
    }

    // A click on a service row or a tab takes focus out of the filter, so the live keys work
    // immediately. Page Down advances and one Esc clears, as after a click on a song or an item.
    void clickingAServiceRowOrATabGivesTheKeysBackToTheOutput()
    {
        QQuickWindow *window = liveOperatorWindow();   // a 3-slide song live at slide 0
        QVERIFY(m_services->createService("Sunday"));
        QQuickItem *filter = item(window, "songSearch");

        serviceRow(window, m_services->openId());   // shows the list before the filter has focus
        click(window, filter);
        QTRY_VERIFY(filter->hasActiveFocus());
        // Found again after the wait, without serviceRow(), which could click away from the filter.
        QQuickItem *row = findServiceRow(window, m_services->openId());
        QVERIFY(row && row->isVisible());
        click(window, row);
        QVERIFY(!filter->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 1);

        // The drill header's "…" too: once its menu closes, focus doesn't go back to the filter.
        click(window, filter);
        QTRY_VERIFY(filter->hasActiveFocus());
        QObject *menu = window->findChild<QObject *>("serviceMenu");
        QVERIFY(menu);
        click(window, item(window, "drillMenu"));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(!filter->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 2);

        click(window, filter);
        QTRY_VERIFY(filter->hasActiveFocus());
        click(window, item(window, "mediaTab"));
        QVERIFY(!filter->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());
    }

    // #164: in Show mode a click on a media file puts it on the background at once. The
    // text layer and the slide stay, and the keys still drive the slides.
    void clickingAMediaFileInShowPutsItOnTheBackground()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();   // a 3-slide song live at slide 0
        const QString text = m_live->currentText();

        click(window, mediaTile(window, sunrise));
        QTRY_COMPARE(m_live->backgroundId(), sunrise);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->currentText(), text);
        QVERIFY(!m_live->textCleared());

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #164: outside Show mode a click on a media file selects it and leaves the output alone.
    // Reflow is the only other mode with the sidebar (#554).
    void outsideShowAMediaClickOnlySelects()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("reflow"));

        click(window, mediaTile(window, sunrise));
        // The grid can rebuild its tiles during a wait, so each use looks up the tile again.
        QTRY_VERIFY(findMediaTile(window, sunrise) && findMediaTile(window, sunrise)->property("isSelected").toBool());
        QCOMPARE(m_live->backgroundId(), QString());
        QVERIFY(!findMediaTile(window, sunrise)->property("isLive").toBool());

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        click(window, mediaTile(window, sunrise));
        QTRY_COMPARE(m_live->backgroundId(), sunrise);
        QTRY_VERIFY(findMediaTile(window, sunrise) && findMediaTile(window, sunrise)->property("isLive").toBool());
    }

private:
    // These are the sidebar's menus. Submenus and a dialog's menus are left out, because they open only from their menu
    // or dialog. tst_settingsmenus opens the dialogs' menus (#573).
    static QList<QObject *> sidebarMenus(QQuickWindow *window)
    {
        QList<QObject *> menus = item(window, "sidebar")->findChildren<QObject *>();
        menus.removeIf([](const QObject *object) {
            const QObject *outer = object->parent();
            while (outer && !outer->inherits("QQuickPopup"))
                outer = outer->parent();
            return outer || !object->inherits("QQuickMenu");
        });
        return menus;
    }

    QStringList titles() const
    {
        QStringList list;
        for (const QVariant &i : m_services->items())
            list << i.toMap()["title"].toString();
        return list;
    }

    // Returns the bar at the left edge of a sidebar row, if the row shows one.
    static QQuickItem *edgeBar(QQuickItem *row)
    {
        QQuickItem *bar = row ? findItem(row, "edgeBar") : nullptr;
        return bar && bar->isVisible() ? bar : nullptr;
    }

    // Returns whether `row` shows a left-edge bar `width` px wide in the Theme color `token`.
    bool edgeBarIs(QQuickItem *row, qreal width, const char *token) const
    {
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QQuickItem *bar = edgeBar(row);
        return bar && bar->width() == width
               && bar->property("color").value<QColor>() == theme->property(token).value<QColor>();
    }

    // Drags service row `from` onto the middle of row `onto`.
    static void dragRow(QQuickWindow *window, const QString &from, const QString &onto)
    {
        QQuickItem *a = item(window, from);
        QQuickItem *b = item(window, onto);
        const QPoint start = a->mapToScene(QPointF(a->width() / 2, a->height() / 2)).toPoint();
        const QPoint end = b->mapToScene(QPointF(b->width() / 2, b->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(window, start + (end - start) * step / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
    }

    PresentationLibrary *presentations() const
    {
        return m_engine->singletonInstance<PresentationLibrary *>("Visualis.Ui", "PresentationLibrary");
    }

    // Triggers the menu item `name`, which asks for a folder.
    static bool chooseExport(QQuickWindow *window, const QString &name)
    {
        QObject *action = window->findChild<QObject *>(name);
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action, "triggered")
               && QTest::qWaitFor([window] {
                      return window->findChild<QObject *>("exportItemFolderDialog")->property("visible").toBool();
                  });
    }
    // Picks a folder in the open folder dialog. Checks that the export's `folder` holds one file named for
    // `title`, and that the outcome dialog shows `outcome`.
    void exportInto(QQuickWindow *window, const QString &outcome, const QString &folder, const QString &title)
    {
        QTemporaryDir out;
        auto *exporter = m_engine->singletonInstance<LibraryExporter *>("Visualis.Ui", "LibraryExporter");
        QObject *dialog = window->findChild<QObject *>("exportItemFolderDialog");
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(out.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!exporter->running());
        QCOMPARE(exporter->status(), LibraryExporter::Status::Done);
        const QStringList files = QDir(exporter->folder() + u'/' + folder).entryList(QDir::Files);
        QCOMPARE(files.size(), 1);
        QVERIFY2(files.first().contains(title), qPrintable(files.first()));
        QObject *report = window->findChild<QObject *>("exportLibraryDialog");
        QVERIFY(report->property("visible").toBool());
        QCOMPARE(report->property("title").toString(), outcome);
    }

    // Picks a folder in the open folder dialog. Checks that the export made `folder` with a picture in it, and
    // that the outcome dialog shows.
    void exportSlidesInto(QQuickWindow *window, const QString &folder)
    {
        QTemporaryDir out;
        auto *exporter = m_engine->singletonInstance<SlideExporter *>("Visualis.Ui", "SlideExporter");
        QObject *dialog = window->findChild<QObject *>("exportItemFolderDialog");
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(out.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY_WITH_TIMEOUT(!exporter->running(), 30'000);   // the tests' renderer is slow on a busy Mac
        QVERIFY2(exporter->status() == SlideExporter::Status::Done, qPrintable(exporter->report()));
        QCOMPARE(QFileInfo(exporter->folder()).fileName(), folder);
        QVERIFY(!QDir(exporter->folder()).entryList({"*.png"}, QDir::Files).isEmpty());
        QObject *report = window->findChild<QObject *>("slideExportDialog");
        QVERIFY(report->property("visible").toBool());
        QCOMPARE(report->property("title").toString(), QString("Slides exported"));
    }

    // Chooses menu item `name`, which opens the Print dialog for `title`, and prints. Checks that the PDF is
    // named after `title`, and that the dialog closes once the PDF app has the PDF. `meanwhile` runs while
    // the dialog is open.
    void printFrom(QQuickWindow *window, const QString &name, const QString &title, bool isService,
                   const std::function<void()> &meanwhile = {})
    {
        QTemporaryDir out;
        QStringList opened;
        auto *printer = m_engine->singletonInstance<SheetPrinter *>("Visualis.Ui", "SheetPrinter");
        printer->setFolder(out.path());
        printer->setOpener([&opened](const QString &path) {
            opened << path;
            return true;
        });
        const auto unhook = qScopeGuard([printer] { printer->setOpener([](const QString &) { return false; }); });
        QObject *action = window->findChild<QObject *>(name);
        QVERIFY(action && action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "triggered"));
        QObject *dialog = window->findChild<QObject *>("printDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Print \"%1\"").arg(title));
        auto *words = window->findChild<QQuickItem *>("printWords");
        QCOMPARE(words->isVisible(), isService);
        QVERIFY(!words->property("checked").toBool());
        if (meanwhile)
            meanwhile();
        click(window, item(window, "printOpenPdf"));
        QTRY_COMPARE(opened, QStringList{out.filePath(title + ".pdf")});
        QTRY_VERIFY(!dialog->property("visible").toBool());
    }

    // Shows the Media tab's presentations and returns the first tile.
    static QQuickItem *presentationTile(QQuickWindow *window)
    {
        click(window, item(window, "mediaTab"));
        click(window, item(window, "mediaKindPresentations"));
        QQuickItem *tile = nullptr;
        for (int waited = 0; !tile && waited < 2000; waited += 20) {
            tile = findItem(window->contentItem(), QStringLiteral("presentationTile0"));
            if (!tile)
                QTest::qWait(20);
        }
        if (!tile)
            qFatal("no presentation tile");
        return tile;
    }
};

QTEST_MAIN(SidebarTest)
#include "tst_sidebar.moc"

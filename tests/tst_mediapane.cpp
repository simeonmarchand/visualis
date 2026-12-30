#include "fakecloud.h"
#include "operatorharness.h"

#include "input/inputmappings.h"
#include "library/library.h"
#include "library/medialibrary.h"
#include "library/mediaplaylists.h"
#include "media/mediaplaylist.h"
#include "output/testpattern.h"
#include "ui/mediapanesettings.h"

#include <QFontMetricsF>
#include <QImage>
#include <QMouseEvent>
#include <QPointer>
#include <QQmlProperty>
#include <QRegularExpression>
#include <QSemaphore>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlQuery>

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests for the media pane's playlists (#419) and its grid and list views (#575): each entry point,
// and dragging a tile within a playlist. tst_mediaplaylists covers the edits, tst_mediapanesettings
// covers the views' settings, and tst_sidebar covers dragging into the service.
class MediaPaneTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QSettings().clear();   // a test's view and size don't carry over to the next
        QVERIFY(initHarness());
    }
    void cleanup() { m_engine.reset(); }

    // #631: a file that iCloud removed from this Mac has a mark until it arrives.
    void aFileInICloudHasAMark()
    {
        const QString id = importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        const auto mark = [&] { return findItem(item(window, "mediaTile0"), "inCloudMark"); };
        QVERIFY(!mark()->isVisible());
        QVERIFY(quietMediaDownload(*m_engine));
        media()->noteInCloud(QUuid::fromString(id));
        QTRY_VERIFY(mark()->isVisible());
        QVERIFY(item(window, "mediaTile0")->property("tooltip").toString().contains("\"Cross.png\" is still in iCloud."));
        snapshot(window, "media-pane-in-icloud");
        media()->setInCloud({});
        QTRY_VERIFY(!mark()->isVisible());
        QVERIFY(!item(window, "mediaTile0")->property("tooltip").toString().contains("iCloud"));
    }

    // #631: the longest text beside the background controls fits.
    void theBackgroundStatusHasRoomForADownload()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *status = item(window, "backgroundStatus");
        status->setProperty("text", "Downloading (iCloud)");
        QTRY_VERIFY(status->width() > 0 && status->property("contentWidth").toReal() > 100);
        snapshot(window, "background-downloading");
        QVERIFY(!status->property("truncated").toBool());
    }

    // #419: the button above the media grid creates, opens, renames and deletes playlists.
    // tst_mediaplaylists covers the edits.
    void thePlaylistButtonCreatesOpensRenamesAndDeletesPlaylists()
    {
        importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QCOMPARE(openPlaylistName(window), QStringLiteral("All Media"));
        QCOMPARE(shownMedia(window), QStringList{"Cross.png"});
        QObject *menu = window->findChild<QObject *>("mediaPlaylistMenu");
        QObject *newDialog = window->findChild<QObject *>("newMediaPlaylistDialog");
        QObject *dialog = window->findChild<QObject *>("renameMediaPlaylistDialog");
        QVERIFY(menu && newDialog && dialog);
        const auto pick = [&](const QString &entry) {
            click(window, "mediaPlaylistButton");
            return QTest::qWaitFor([&] { return menu->property("opened").toBool(); }) && trigger(menu, entry)
                   && QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([&] { return !menu->property("visible").toBool(); });
        };

        click(window, "mediaPlaylistButton");
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(!popupItem(menu, "renameMediaPlaylist")->isVisible());   // All Media is always there
        QVERIFY(!popupItem(menu, "deleteMediaPlaylist")->isVisible());
        // The arrow keys and Return would still reach a hidden item that is enabled.
        QVERIFY(!popupItem(menu, "renameMediaPlaylist")->isEnabled());
        QVERIFY(!popupItem(menu, "deleteMediaPlaylist")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        QVERIFY(pick("newMediaPlaylist"));
        QVERIFY(giveName(newDialog, "Loops"));
        QTRY_COMPARE(openPlaylistName(window), QStringLiteral("Loops"));   // a new playlist opens
        QVERIFY(shownMedia(window).isEmpty());
        QVERIFY(pick("newMediaPlaylist"));
        QVERIFY(giveName(newDialog, "Christmas"));
        QTRY_COMPARE(openPlaylistName(window), QStringLiteral("Christmas"));

        // When the name is taken, the dialog stays open and says why.
        QVERIFY(pick("renameMediaPlaylist"));
        QTRY_COMPARE(dialog->findChild<QObject *>("nameField")->property("text").toString(), QStringLiteral("Christmas"));
        QVERIFY(giveName(dialog, "loops"));
        QTRY_VERIFY(dialog->property("problem").toString().contains("already"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(giveName(dialog, "Advent"));
        QTRY_COMPARE(openPlaylistName(window), QStringLiteral("Advent"));

        const QString loops = playlists()->entries()[0].toMap().value("id").toString();
        QVERIFY(pick("mediaPlaylist_" + loops));
        QCOMPARE(openPlaylistName(window), QStringLiteral("Loops"));
        click(window, "mediaPlaylistButton");
        QTRY_VERIFY(menu->property("opened").toBool());
        snapshot(window, "media-playlist-menu");
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(pick("deleteMediaPlaylist"));
        QObject *confirm = window->findChild<QObject *>("mediaPlaylistDeleteDialog");
        QTRY_VERIFY(confirm->property("opened").toBool());
        QCOMPARE(playlists()->entries().size(), 2);
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_COMPARE(openPlaylistName(window), QStringLiteral("All Media"));
        QCOMPARE(playlists()->entries().size(), 1);
        QCOMPARE(shownMedia(window), QStringList{"Cross.png"});

        QVERIFY(pick("mediaPlaylist_" + playlists()->entries()[0].toMap().value("id").toString()));
        QCOMPARE(openPlaylistName(window), QStringLiteral("Advent"));
        QVERIFY(pick("mediaPlaylistAll"));
        QCOMPARE(openPlaylistName(window), QStringLiteral("All Media"));
    }

    void aMediaTilesMenuAddsItToAPlaylist()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        const QString loops = playlists()->add("Loops", {dove});
        QQuickWindow *window = liveOperatorWindow();
        QObject *menu = window->findChild<QObject *>("mediaTileMenu");
        QObject *submenu = window->findChild<QObject *>("addToPlaylistMenu");
        QVERIFY(menu && submenu);
        const auto openSubmenu = [&](const QString &asset) {
            rightClick(window, mediaTile(window, asset));
            return QTest::qWaitFor([&] { return menu->property("opened").toBool(); })
                   && QMetaObject::invokeMethod(submenu, "open")
                   && QTest::qWaitFor([&] { return submenu->property("opened").toBool(); });
        };
        QVERIFY(openSubmenu(dove));
        QVERIFY(!popupItem(submenu, "addToPlaylist_" + loops));   // it's in there
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        QVERIFY(openSubmenu(cross));
        snapshot(window, "media-tile-add-to-playlist");
        QVERIFY(trigger(submenu, "addToPlaylist_" + loops));
        QCOMPARE(playlists()->mediaIn(loops), (QStringList{dove, cross}));
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        QVERIFY(openSubmenu(cross));
        QVERIFY(trigger(submenu, "addToNewPlaylist"));
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QVERIFY(giveName(window->findChild<QObject *>("newMediaPlaylistDialog"), "Easter"));
        QCOMPARE(playlists()->entries().size(), 2);
        QCOMPARE(playlists()->mediaIn(playlists()->entries()[1].toMap().value("id").toString()), QStringList{cross});
        QCOMPARE(openPlaylistName(window), QStringLiteral("All Media"));
    }

    // #574: the playlist's menu sets how long all its stills stay up. If a length can't be saved, the
    // dialog stays open and says why.
    void thePlaylistsMenuSetsHowLongItsStillsStayUp()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove"), other = importImage("Other");
        const QString loops = playlists()->add("Announcements", {dove, cross});
        QQuickWindow *window = liveOperatorWindow();
        QObject *menu = window->findChild<QObject *>("mediaPlaylistMenu");
        QObject *dialog = window->findChild<QObject *>("stillLengthDialog");
        QVERIFY(menu && dialog);
        click(window, item(window, "mediaTab"));
        click(window, "mediaPlaylistButton");
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(!popupItem(menu, "playlistStillLength")->isVisible());   // All Media has no order
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        openPlaylist(window, loops);
        click(window, "mediaPlaylistButton");
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(popupItem(menu, "playlistStillLength")->isVisible());
        QVERIFY(trigger(menu, "playlistStillLength"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "stillLengthSubject")->property("text").toString(),
                 QStringLiteral("2 stills in \"Announcements\""));
        QCOMPARE(item(window, "stillLengthSeconds")->property("value").toInt(), 10);
        snapshot(window, "still-length-playlist");
        {
            OtherProgram program(m_songs->library()->folder());
            QVERIFY(program.holdWriteLock());
            click(window, "stillLengthSave");
            QTRY_VERIFY(item(window, "stillLengthProblem")->isVisible());
            QVERIFY(dialog->property("visible").toBool());
        }
        // This length is over an hour, and has more milliseconds than an int can hold.
        dialog->setProperty("seconds", 99'999 * 60);
        click(window, "stillLengthSave");
        QTRY_VERIFY(dialog->property("problem").toString().contains("1 second to 1 hour"));
        QCOMPARE(media()->asset(cross).value("stillMs").toInt(), 0);
        dialog->setProperty("seconds", 10);
        click(window, "stillLengthSave");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(media()->asset(cross).value("stillMs").toInt(), 10'000);
        QCOMPARE(media()->asset(dove).value("stillMs").toInt(), 10'000);
        QCOMPARE(media()->asset(other).value("stillMs").toInt(), 0);

        // Opened again, it starts from the length the stills now have.
        QVERIFY(media()->setStillMs({cross, dove}, 30'000));
        click(window, "mediaPlaylistButton");
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(trigger(menu, "playlistStillLength"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(item(window, "stillLengthSeconds")->property("value").toInt(), 30);
    }

    // #574: a click in an open playlist starts a run, and the rail shows the next file. The rail's pause
    // button stops the clock. The same file clicked in All Media doesn't start a run.
    void aClickInAPlaylistStartsARun()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        const QString loops = playlists()->add("Announcements", {cross, dove});
        QVERIFY(media()->setStillMs({cross, dove}, 600'000));
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *next = item(window, "backgroundNext");
        click(window, item(window, "mediaTab"));
        click(window, mediaTile(window, cross));
        QTRY_COMPARE(m_live->backgroundId(), cross);
        QVERIFY(!next->isVisible());

        openPlaylist(window, loops);
        click(window, mediaTile(window, cross));
        QTRY_VERIFY(next->isVisible());
        QCOMPARE(item(window, "backgroundNextTitle")->property("text").toString(), QStringLiteral("Next: Dove"));
        QVERIFY(item(window, "backgroundNextTime")->property("text").toString().startsWith("in "));
        snapshot(window, "rail-next");
        click(window, "backgroundNextPause");
        QVERIFY(m_live->backgroundPaused());
        QTRY_VERIFY(item(window, "backgroundNextTime")->property("text").toString().startsWith("paused, "));
        snapshot(window, "rail-next-paused");

        m_live->clearBackground();
        QTRY_VERIFY(!next->isVisible());
    }

    // #423. The rail's previous and next buttons run prev_background and next_background. The buttons are
    // there only while the background is from a playlist with another file.
    void theStepButtonsGoThroughThePlaylist()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove"), lamb = importImage("Lamb");
        const QString loops = playlists()->add("Loops", {cross, dove, lamb});
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *steps = item(window, "backgroundSteps");
        QVERIFY(m_live->pickBackground(cross));
        QTRY_COMPARE(item(window, "backgroundStatus")->property("text").toString(), QStringLiteral("Showing a still"));
        QVERIFY(!steps->isVisible());

        QVERIFY(m_live->pickBackground(cross, loops));
        QTRY_VERIFY(steps->isVisible());
        m_live->clearBackground();   // Show appears in the row, and the first click takes it away
        window->grabWindow();   // runs the layouts' polish, which places the row
        const QPoint next = centre(item(window, "backgroundNextFile"));
        QTest::mouseClick(window, Qt::LeftButton, {}, next);
        QVERIFY(!m_live->backgroundCleared());
        window->grabWindow();
        QTest::mouseClick(window, Qt::LeftButton, {}, next);   // the button hasn't moved
        QCOMPARE(m_live->backgroundId(), lamb);
        click(window, "backgroundPrevious");
        QCOMPARE(m_live->backgroundId(), dove);
        QTest::keyClick(window, Qt::Key_Right);   // the buttons don't take the slides' keys
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #423. The Background card's controls fit in the rail at its narrowest width.
    void theStepButtonsFitTheNarrowestRail_data()
    {
        QTest::addColumn<QString>("shows");
        QTest::addColumn<bool>("cleared");
        QTest::newRow("still") << "still" << false;
        QTest::newRow("still, cleared") << "still" << true;
        QTest::newRow("video") << "video" << false;
        QTest::newRow("video, cleared") << "video" << true;
        QTest::newRow("no playlist") << "no-playlist" << false;
    }
    void theStepButtonsFitTheNarrowestRail()
    {
        QFETCH(QString, shows);
        QFETCH(bool, cleared);
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        const QString loops = playlists()->add("Announcements", {cross, dove});
        QVERIFY(media()->setStillMs({cross, dove}, 600'000));
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *rail = item(window, "rightRail");
        QVERIFY(m_live->pickBackground(cross, shows == "no-playlist" ? QString() : loops));
        QTRY_COMPARE(item(window, "backgroundSteps")->isVisible(), shows != "no-playlist");
        QTRY_COMPARE(item(window, "backgroundStatus")->property("text").toString(), QStringLiteral("Showing a still"));
        // Videos don't decode offscreen, so the test shows a video's row over the still.
        if (shows == "video")
            QVERIFY(QQmlProperty(item(window, "backgroundTransport"), "visible").write(true));
        if (cleared)
            m_live->clearBackground();
        snapshot(window, "rail-" + shows + (cleared ? "-cleared" : "") + "-300");
        QVERIFY(QQmlProperty(rail, "SplitView.preferredWidth", qmlContext(rail)).write(1));
        QTRY_COMPARE(rail->width(), 250);
        window->grabWindow();
        snapshot(window, "rail-" + shows + (cleared ? "-cleared" : "") + "-250");

        QStringList buttons{"chooseBackground", "backgroundFade"};
        if (shows != "no-playlist")
            buttons << "backgroundPrevious" << "backgroundNextFile";
        if (shows == "video")
            buttons << "backgroundPlayPause" << "backgroundLoop" << "backgroundMute";
        const QQuickItem *card = item(window, "templatesButton");   // as wide as the card's contents
        const QRectF room = card->mapRectToScene(QRectF(0, 0, card->width(), card->height()));
        for (const QString &name : std::as_const(buttons)) {
            const QQuickItem *button = item(window, name);
            const QRectF at = button->mapRectToScene(QRectF(0, 0, button->width(), button->height()));
            QVERIFY2(button->isVisible() && button->width() >= button->implicitWidth(), qPrintable(name));
            QVERIFY2(at.left() >= room.left() && at.right() <= room.right() && at.bottom() <= room.top(), qPrintable(name));
        }
    }

    // In a playlist, the tile's menu also moves the file and removes it from the playlist. All Media's
    // order is fixed, so its menu has none of these items.
    void aTilesMenuInAPlaylistMovesAndRemovesTheFile()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove"), lamb = importImage("Lamb");
        const QString loops = playlists()->add("Loops", {lamb, cross, dove});
        QQuickWindow *window = liveOperatorWindow();
        QObject *menu = window->findChild<QObject *>("mediaTileMenu");
        const QStringList entries{"removeFromPlaylist", "moveMediaEarlier", "moveMediaLater"};
        const auto pick = [&](const QString &asset, const QString &entry) {
            rightClick(window, mediaTile(window, asset));
            return QTest::qWaitFor([&] { return menu->property("opened").toBool(); })
                   && (entry.isEmpty() || trigger(menu, entry)) && QMetaObject::invokeMethod(menu, "dismiss")
                   && QTest::qWaitFor([&] { return !menu->property("visible").toBool(); });
        };
        rightClick(window, mediaTile(window, cross));
        QTRY_VERIFY(menu->property("opened").toBool());
        for (const QString &entry : entries)
            QVERIFY2(!popupItem(menu, entry)->isVisible() && !popupItem(menu, entry)->isEnabled(), qPrintable(entry));
        QCOMPARE(popupItem(menu, "deleteMedia")->property("text").toString(), QStringLiteral("Delete…"));
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        openPlaylist(window, loops);
        QTRY_COMPARE(shownMedia(window), (QStringList{"Lamb.png", "Cross.png", "Dove.png"}));
        rightClick(window, mediaTile(window, lamb));
        QTRY_VERIFY(menu->property("opened").toBool());
        snapshot(window, "media-playlist-tile-menu");
        QCOMPARE(popupItem(menu, "deleteMedia")->property("text").toString(), QStringLiteral("Delete from Library…"));
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(!popupItem(menu, "moveMediaEarlier")->isEnabled());   // it's first
        QVERIFY(popupItem(menu, "moveMediaLater")->isEnabled());
        QVERIFY(pick(lamb, "moveMediaLater"));
        QTRY_COMPARE(shownMedia(window), (QStringList{"Cross.png", "Lamb.png", "Dove.png"}));
        QVERIFY(pick(dove, "moveMediaEarlier"));
        QTRY_COMPARE(shownMedia(window), (QStringList{"Cross.png", "Dove.png", "Lamb.png"}));
        QVERIFY(pick(dove, "removeFromPlaylist"));
        QTRY_COMPARE(shownMedia(window), (QStringList{"Cross.png", "Lamb.png"}));
        QCOMPARE(media()->assets().size(), 3);

        media()->setSearch("lamb");   // the places between the files that don't match are unknown
        QTRY_COMPARE(shownMedia(window), QStringList{"Lamb.png"});
        QVERIFY(pick(lamb, {}));
        QVERIFY(!popupItem(menu, "moveMediaEarlier")->isEnabled());
        QVERIFY(!popupItem(menu, "moveMediaLater")->isEnabled());
        media()->setSearch("");
    }

    // #419: in a playlist, Delete removes the file from the playlist without asking. It never deletes the file.
    void theDeleteKeyTakesAFileOffTheOpenPlaylist()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        const QString loops = playlists()->add("Loops", {cross, dove});
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));   // a click in Show takes it live
        openPlaylist(window, loops);
        click(window, mediaTile(window, cross));
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_COMPARE(playlists()->mediaIn(loops), QStringList{dove});
        QTest::keyClick(window, Qt::Key_Delete);   // one click allows one removal
        QTest::qWait(50);
        QCOMPARE(playlists()->mediaIn(loops), QStringList{dove});
        QVERIFY(!window->findChild<QObject *>("mediaDeleteDialog")->property("visible").toBool());
        QCOMPARE(media()->assets().size(), 2);
    }

    // Deleting the file from the library still asks, and names the playlists it's in without a warning.
    void deletingAFileFromTheLibraryNamesItsPlaylists()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        const QString loops = playlists()->add("Loops", {cross});
        playlists()->add("Easter", {cross});
        QQuickWindow *window = liveOperatorWindow();
        openPlaylist(window, loops);
        QObject *menu = window->findChild<QObject *>("mediaTileMenu");
        QObject *dialog = window->findChild<QObject *>("mediaDeleteDialog");
        rightClick(window, mediaTile(window, cross));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(trigger(menu, "deleteMedia"));
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(popupItem(dialog, "mediaDeletePlaylists")->property("text").toString(),
                 QStringLiteral("It's also taken off the playlists “Loops”, “Easter”."));
        QCOMPARE(popupItem(dialog, "mediaDeleteText")->property("tone").toString(), QStringLiteral("neutral"));
        snapshot(window, "media-delete-playlists");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_COMPARE(media()->assets().size(), 1);
        QTRY_VERIFY(shownMedia(window).isEmpty());
        QTRY_VERIFY(!dialog->property("visible").toBool());

        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, dove), Q_ARG(QString, "Dove.png")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!popupItem(dialog, "mediaDeletePlaylists")->isVisible());
    }

    // #607. A failed read must not look as if nothing uses the file. Delete still works.
    void theDeleteDialogSaysWhenItCouldntCheck()
    {
        const QString cross = importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QVERIFY(QSqlQuery(m_songs->library()->database()).exec("DROP TABLE template"));
        QObject *dialog = window->findChild<QObject *>("mediaDeleteDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, cross), Q_ARG(QString, "Cross.png")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QObject *text = popupItem(dialog, "mediaDeleteText");
        QCOMPARE(text->property("text").toString(),
                 QStringLiteral("Visualis couldn't check what uses it. If something does, nothing will show in its place."));
        QCOMPARE(text->property("tone").toString(), QStringLiteral("danger"));
        snapshot(window, "media-delete-unchecked");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(media()->assets().isEmpty());
    }

    // #607. A key or a MIDI cue can set a file as the background. A profile another computer uses counts too.
    void theDeleteDialogNamesAKeyOrMidiCue()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(mappings->setRow(mappings->addMidiRow(), {{"command", "set_background"}, {"argument", cross}}));
        QVERIFY(mappings->addProfile() > 0);   // the new profile is active and has no such row
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QObject *dialog = window->findChild<QObject *>("mediaDeleteDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, cross), Q_ARG(QString, "Cross.png")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QObject *text = popupItem(dialog, "mediaDeleteText");
        QCOMPARE(text->property("text").toString(),
                 QStringLiteral("It's used by a key or a MIDI cue. Nothing will show in its place."));
        QCOMPARE(text->property("tone").toString(), QStringLiteral("danger"));

        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, dove), Q_ARG(QString, "Dove.png")));
        QCOMPARE(text->property("text").toString(), QStringLiteral("It's removed from the library."));
        QCOMPARE(text->property("tone").toString(), QStringLiteral("neutral"));
    }

    // #610. The dialog still names a key that uses the file when the library couldn't be read.
    void theDeleteDialogNamesAKeyWhenItCouldntCheckTheLibrary()
    {
        const QString cross = importImage("Cross");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(mappings->setRow(mappings->addMidiRow(), {{"command", "set_background"}, {"argument", cross}}));
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QVERIFY(QSqlQuery(m_songs->library()->database()).exec("DROP TABLE template"));
        QObject *dialog = window->findChild<QObject *>("mediaDeleteDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, cross), Q_ARG(QString, "Cross.png")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(popupItem(dialog, "mediaDeleteText")->property("text").toString(),
                 QStringLiteral("It's used by a key or a MIDI cue. Nothing will show in its place. "
                                "Visualis couldn't check what else uses it."));
    }

    // #610. When the mappings can't be read, the dialog says so and still names what else uses the file.
    void theDeleteDialogSaysWhenItCouldntCheckTheMappings()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        QVERIFY(m_songs->library()->setSetting(visualis::kChurchLogoSetting, dove).ok());
        QVERIFY(m_songs->library()->setSetting("input_mappings", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read"));
        m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings")->reload();
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QObject *dialog = window->findChild<QObject *>("mediaDeleteDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, cross), Q_ARG(QString, "Cross.png")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QObject *text = popupItem(dialog, "mediaDeleteText");
        QCOMPARE(text->property("text").toString(),
                 QStringLiteral("Visualis couldn't check what uses it. If something does, nothing will show in its place."));
        QCOMPARE(text->property("tone").toString(), QStringLiteral("danger"));

        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, dove), Q_ARG(QString, "Dove.png")));
        QCOMPARE(text->property("text").toString(),
                 QStringLiteral("It's used by the church logo. Nothing will show in its place. "
                                "Visualis couldn't check what else uses it."));
    }

    // #610. A playlist may hold the file when the playlists can't be read.
    void theDeleteDialogSaysWhenItCouldntCheckThePlaylists()
    {
        const QString cross = importImage("Cross");
        QVERIFY(m_songs->library()->setSetting(visualis::savedMediaPlaylists().setting, "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("media playlists couldn't be read"));
        emit m_songs->libraryChanged();
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QObject *dialog = window->findChild<QObject *>("mediaDeleteDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, cross), Q_ARG(QString, "Cross.png")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(popupItem(dialog, "mediaDeleteText")->property("text").toString().startsWith("Visualis couldn't check"));
    }

    // An import in the media pane adds the files to the open playlist.
    void importingWithAPlaylistOpenAddsTheFilesToIt()
    {
        const QString loops = playlists()->add("Loops");
        QQuickWindow *window = liveOperatorWindow();
        openPlaylist(window, loops);
        QTemporaryDir in;
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(in.filePath("Waves.png")));
        QObject *dialog = window->findChild<QObject *>("mediaFolderDialog");
        QVERIFY(dialog && QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(in.path())));
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QVERIFY(finished.wait(10'000));
        QTRY_COMPARE(shownMedia(window), QStringList{"Waves.png"});
        QCOMPARE(openPlaylistName(window), QStringLiteral("Loops"));
    }

    // An export can put the same playlist in two libraries. The playlist's files can still differ.
    void openingAnotherLibraryShowsAllMedia()
    {
        const QString loops = playlists()->add("Loops");
        const QString saved = m_songs->library()->setting("media_playlists");
        const QString other = m_dir.filePath(QString::number(++m_libraries));
        QVERIFY(Library::open(other).library->setSetting("media_playlists", saved).ok());
        QQuickWindow *window = liveOperatorWindow();
        openPlaylist(window, loops);
        QVERIFY(m_songs->openLibrary(other));
        QCOMPARE(playlists()->entries().size(), 1);
        QTRY_COMPARE(openPlaylistName(window), QStringLiteral("All Media"));
    }

    void whyAPlaylistEditFailedShowsInThePane()
    {
        const QString cross = importImage("Cross");
        const QString loops = playlists()->add("Loops", {cross});
        QQuickWindow *window = liveOperatorWindow();
        openPlaylist(window, loops);
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        QVERIFY(!playlists()->removeMedia(loops, cross));
        QTRY_VERIFY(shown(window, "mediaPlaylistReport"));
        QVERIFY(item(window, "mediaPlaylistReport")->property("text").toString().contains("in use by another program"));
    }

    // Smoke test. Each of the pane's two messages has its own × (#619).
    void thePanesMessagesClose()
    {
        const QString cross = importImage("Cross");   // leaves "Imported 1 file."
        const QString loops = playlists()->add("Loops", {cross});
        QQuickWindow *window = liveOperatorWindow();
        openPlaylist(window, loops);
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            // The log keeps the message once it's closed.
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Couldn't save the media playlists: .*in use by another program"));
            QVERIFY(!playlists()->removeMedia(loops, cross));
        }
        QTRY_VERIFY(shown(window, "mediaPlaylistReport"));
        QTRY_VERIFY(shown(window, "mediaReport"));
        QTRY_VERIFY(item(window, "mediaPlaylistReportClose")->x() > 0);   // laid out
        snapshot(window, "media-pane-messages");

        click(window, "mediaPlaylistReportClose");
        QCOMPARE(playlists()->report(), QString());
        QTRY_VERIFY(!shown(window, "mediaPlaylistReport"));
        QVERIFY(shown(window, "mediaReport"));
        click(window, "mediaReportClose");
        QCOMPARE(media()->report(), QString());
        QTRY_VERIFY(!shown(window, "mediaReport"));
        QVERIFY(m_live->hasSlide());   // nothing live changed
    }

    // Closing a tall message moves the media up under the pointer. The second click of a double-click on
    // the × must not put the file there on screen (#619).
    void aDoubleClickOnTheCloseTakesNothingLive()
    {
        importStills(24);   // more than the pane shows
        QTemporaryDir in;
        QList<QUrl> files;
        for (int i = 0; i < 6; ++i) {   // skipped, each with a line in the message
            files << QUrl::fromLocalFile(in.filePath(QStringLiteral("Damaged %1.png").arg(i)));
            QFile damaged(files.last().toLocalFile());
            QVERIFY(damaged.open(QIODevice::WriteOnly) && damaged.write("not an image") > 0);
        }
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(media()->importFiles(files));
        QVERIFY(finished.wait(20'000));
        QQuickWindow *window = liveOperatorWindow();
        settings()->setView(MediaPaneSettings::List);   // full-width rows, so one is under the ×
        click(window, "mediaTab");
        QTRY_VERIFY(shown(window, "mediaReport"));
        QTRY_VERIFY(item(window, "mediaReportClose")->x() > 0);   // laid out
        waitForPictures();
        const QString before = m_live->backgroundId();

        // QTest's double-click sends both clicks before the pane is laid out again, so this sends its own.
        const QPointF at = centreOf(*item(window, "mediaReportClose"));
        const auto clickAt = [&](quint64 ms) {
            QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            press.setTimestamp(ms);
            QCoreApplication::sendEvent(window, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            release.setTimestamp(ms + 5);
            QCoreApplication::sendEvent(window, &release);
        };
        QQuickItem *grid = item(window, "mediaGrid");
        QVERIFY(!grid->contains(grid->mapFromScene(at)));
        const quint64 now = 1'000'000'000;   // after any click QTest sent
        clickAt(now);
        QCOMPARE(media()->report(), QString());
        QTRY_VERIFY(grid->contains(grid->mapFromScene(at)));   // it grew into the message's place
        clickAt(now + 100);
        QCOMPARE(m_live->backgroundId(), before);
        clickAt(now + 5000);   // a click of its own does pick the file
        QVERIFY(m_live->backgroundId() != before);
    }

    // While an import runs, the line is its progress, which has nothing to close (#619).
    void anImportsProgressHasNoClose()
    {
        QQuickWindow *window = liveOperatorWindow();
        click(window, "mediaTab");
        const auto gate = std::make_shared<QSemaphore>();
        media()->setWorkerPause([gate] { gate->tryAcquire(1, 5000); });
        QTemporaryDir in;
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(in.filePath("Dawn.png")));
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(media()->importFiles({QUrl::fromLocalFile(in.filePath("Dawn.png"))}));
        QTRY_VERIFY(shown(window, "mediaReport"));
        QVERIFY(media()->importing());
        QVERIFY(!item(window, "mediaReportClose")->isVisible());
        gate->release(1);
        QVERIFY(finished.wait(10'000));
        QTRY_VERIFY(item(window, "mediaReportClose")->isVisible());
    }

    // The message stays while the saved playlists can't be read, so it has no × (#619).
    void unreadablePlaylistsMessageHasNoClose()
    {
        QVERIFY(m_songs->library()->setSetting("media_playlists", "not JSON").ok());
        QVERIFY(m_songs->openLibrary(m_songs->library()->folder()));
        QVERIFY(!playlists()->readError().isEmpty());
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QTRY_VERIFY(shown(window, "mediaPlaylistReport"));
        QVERIFY(!item(window, "mediaPlaylistReportClose")->isVisible());
    }

    // Dragging a tile or a row onto another moves it to that place. The pane keeps its scroll position.
    void draggingATileReordersThePlaylist_data()
    {
        QTest::addColumn<MediaPaneSettings::View>("view");
        QTest::newRow("grid") << MediaPaneSettings::Grid;
        QTest::newRow("list") << MediaPaneSettings::List;
    }
    void draggingATileReordersThePlaylist()
    {
        QFETCH(MediaPaneSettings::View, view);
        const bool list = view == MediaPaneSettings::List;
        settings()->setView(view);
        QStringList files = importStills(24);
        const QString loops = playlists()->add("Loops", files);
        QQuickWindow *window = serviceOperatorWindow();
        openPlaylist(window, loops);
        QQuickItem *grid = item(window, "mediaGrid");
        QTRY_VERIFY(grid->property("contentHeight").toReal() > grid->height() + 100);
        const auto drag = [&](int from, int to) {
            const QPoint start = centre(mediaTile(window, files[from])), end = centre(mediaTile(window, files[to]));
            QTest::mousePress(window, Qt::LeftButton, {}, start);
            for (int step = 1; step <= 10; ++step)
                QTest::mouseMove(window, start + (end - start) * step / 10);
            QQuickItem *line = findItem(findMediaTile(window, files[to]), "playlistDropLine");
            const bool showsPlace = line && line->isVisible();
            if (showsPlace) {
                // It's between two rows in the list and between two neighbours in the grid. It's on the
                // side of the tile where the file goes.
                [&] {
                    QCOMPARE(line->width() > line->height(), list);
                    const QQuickItem *tile = line->parentItem();
                    const qreal end = list ? line->y() + line->height() : line->x() + line->width();
                    QCOMPARE(qFuzzyCompare(end, list ? tile->height() : tile->width()), to > from);
                    QQuickItem *picture = nullptr;   // the one that follows the pointer
                    forEachItem(window->contentItem(), [&](QQuickItem *item) {
                        if (item->objectName() == "libraryDragPicture" && item->isVisible())
                            picture = item;
                    });
                    QVERIFY(picture);
                    QVERIFY(picture->contains(picture->mapFromScene(centre(tile))));
                }();
            }
            if (from == 0 && showsPlace)
                snapshot(window, list ? "media-playlist-list-drag" : "media-playlist-drag");
            QTest::mouseRelease(window, Qt::LeftButton, {}, end);
            return showsPlace;
        };

        waitForPictures();
        snapshot(window, list ? "media-playlist-list" : "media-playlist");
        QVERIFY(drag(0, 2));   // later: after the file it's dropped on
        files.move(0, 2);
        QTRY_COMPARE(playlists()->mediaIn(loops), files);
        QCOMPARE(m_live->backgroundId(), QString());   // a drag isn't a click: nothing went live

        const qreal scrolled = grid->property("cellHeight").toReal() * 2;
        grid->setProperty("contentY", scrolled);
        QVERIFY(drag(7, 5));   // earlier: before it
        files.move(7, 5);
        QTRY_COMPARE(playlists()->mediaIn(loops), files);
        QTest::qWait(50);
        QCOMPARE(grid->property("contentY").toReal(), scrolled);

        // The filter hides files, so the position a drop refers to is ambiguous.
        media()->setSearch("still");
        QTRY_COMPARE(grid->property("contentY").toReal(), 0.0);   // it's another list now
        QVERIFY(!drag(0, 1));
        QTest::qWait(50);
        QCOMPARE(playlists()->mediaIn(loops), files);
        media()->setSearch("");
    }

    // #575: The button switches the view and takes nothing live. The focus stays where it was, so the
    // keys still control the output.
    void theViewButtonSwitchesBetweenTheGridAndTheList()
    {
        importStills(24);
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QQuickItem *grid = item(window, "mediaGrid");
        const QPointer<QQuickItem> focused = window->activeFocusItem();
        QTRY_COMPARE(grid->property("columns").toInt(), 2);
        QVERIFY(shown(window, "mediaZoomSlider"));
        waitForPictures();
        snapshot(window, "media-all-grid");

        click(window, "mediaViewList");
        QCOMPARE(settings()->view(), MediaPaneSettings::List);
        QCOMPARE(grid->property("columns").toInt(), 1);
        QVERIFY(!shown(window, "mediaZoomSlider"));   // the size is the grid's
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(window->activeFocusItem(), focused.data());
        waitForPictures();
        snapshot(window, "media-all-list");

        click(window, "mediaViewGrid");
        QCOMPARE(settings()->view(), MediaPaneSettings::Grid);
        QCOMPARE(grid->property("columns").toInt(), 2);
        // The tile has its grid layout again. The picture is above the name and as wide as the tile.
        const QQuickItem *picture = findItem(item(window, "mediaTile0"), "libraryTilePicture");
        QCOMPARE(picture->width(), grid->property("cellWidth").toReal() - 8);
        QCOMPARE(picture->height(), std::round(picture->width() * 9 / 16));
    }

    // The slider's steps move and scale the tiles. The tiles don't decode their pictures again.
    void theSliderSetsTheThumbnailSize()
    {
        const QString cross = importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *grid = item(window, "mediaGrid");
        const QPointer<QQuickItem> tile = mediaTile(window, cross);
        const QPointer<QQuickItem> picture = findItem(tile, "libraryTilePicture");
        QVERIFY(picture);
        const QVariant decodedAt = picture->property("sourceSize");
        const QPointer<QQuickItem> focused = window->activeFocusItem();

        QQuickItem *slider = item(window, "mediaZoomSlider");
        const QPoint end = slider->mapToScene(QPointF(slider->width() - 7, slider->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, {}, end);
        QCOMPARE_GT(settings()->tileWidth(), 125);
        QCOMPARE(tile->width(), grid->property("cellWidth").toReal());
        QVERIFY(picture);
        QCOMPARE(picture->property("sourceSize"), decodedAt);
        QCOMPARE(window->activeFocusItem(), focused.data());

        // The controls fit inside the pane's margins when the sidebar is at its minimum width, 220 px.
        QCOMPARE_LE(item(window, "mediaViewControls")->implicitWidth(), 220 - 16);
    }

    // Every click on a size button changes the number of columns. The slider ends at the size that
    // gives one column, because larger sizes would look the same.
    void everySizeStepChangesTheColumns()
    {
        importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QQuickItem *grid = item(window, "mediaGrid"), *slider = item(window, "mediaZoomSlider");
        QQuickItem *in = item(window, "mediaZoomIn"), *out = item(window, "mediaZoomOut");
        const auto columns = [&] { return grid->property("columns").toInt(); };
        QTRY_COMPARE(grid->width(), 262.0);   // the pane's usual width
        QCOMPARE(slider->property("to").toInt(), 132);

        QCOMPARE(columns(), 2);
        click(window, in);
        QCOMPARE(columns(), 1);
        QCOMPARE(settings()->tileWidth(), 132);
        QVERIFY(!in->isEnabled());
        click(window, out);
        QCOMPARE(columns(), 2);
        click(window, out);
        QCOMPARE(columns(), 3);
        QVERIFY(!out->isEnabled());   // four columns would need tiles below the smallest size
    }

    // A size set in a wide pane is kept while the pane is narrower, and applies again once it's wide.
    void aNarrowPaneKeepsTheSizeOfAWideOne()
    {
        settings()->setTileWidth(190);
        importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        click(window, item(window, "mediaTab"));
        QQuickItem *grid = item(window, "mediaGrid"), *slider = item(window, "mediaZoomSlider");
        QTRY_COMPARE(grid->width(), 262.0);
        QCOMPARE(slider->property("value").toInt(), 132);   // its end
        QCOMPARE(settings()->tileWidth(), 190);

        QQuickItem *sidebar = item(window, "sidebar");
        while (sidebar && !QQmlProperty(sidebar, "SplitView.preferredWidth", qmlContext(window)).read().isValid())
            sidebar = sidebar->parentItem();
        QVERIFY(sidebar);
        QVERIFY(QQmlProperty::write(sidebar, "SplitView.preferredWidth", 420, qmlContext(window)));
        QTRY_COMPARE(grid->width(), 412.0);
        QCOMPARE(slider->property("to").toInt(), 200);
        QCOMPARE(slider->property("value").toInt(), 190);
        QCOMPARE(settings()->tileWidth(), 190);

        click(window, "mediaZoomOut");   // from the size in use, not from the slider's old end
        QCOMPARE(grid->property("columns").toInt(), 3);
    }

    // In Show mode a click puts the file on screen, and the tooltip says so (#579). In the other modes
    // a click only selects the file.
    void theTooltipSaysWhatAClickDoes_data()
    {
        QTest::addColumn<int>("view");
        QTest::newRow("grid") << int(MediaPaneSettings::Grid);
        QTest::newRow("list") << int(MediaPaneSettings::List);
    }
    void theTooltipSaysWhatAClickDoes()
    {
        QFETCH(int, view);
        const QString cross = importImage("Cross");
        settings()->setView(MediaPaneSettings::View(view));
        QQuickWindow *window = liveOperatorWindow();
        const auto tooltip = [&] { return mediaTile(window, cross)->property("tooltip").toString(); };
        QVERIFY(tooltip().endsWith("Click to put it on screen"));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QVERIFY(!tooltip().contains("Click"));
    }

    // Black and the logo cover the background, so the background's tile isn't orange while either is on
    // (#579).
    void aCoverTurnsTheLiveFilesOutlineNeutral()
    {
        const QString cross = importImage("Cross");
        QQuickWindow *window = liveOperatorWindow();
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const auto outlineIs = [&](const char *color) {
            return mediaTile(window, cross)->property("highlight").value<QColor>() == theme->property(color).value<QColor>();
        };
        click(window, mediaTile(window, cross));
        QTRY_VERIFY(outlineIs("live"));
        QVERIFY(m_live->goToBlack());
        QTRY_VERIFY(outlineIs("offScreen"));
        // A click wouldn't put a file on screen now, so the tooltip doesn't say that it would.
        QVERIFY(!mediaTile(window, cross)->property("tooltip").toString().contains("Click"));
        QVERIFY(m_live->goToBlack());
        QTRY_VERIFY(outlineIs("live"));
        QVERIFY(mediaTile(window, cross)->property("tooltip").toString().contains("Click"));
        // Nor would it under a test pattern.
        m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern")->choose(TestPattern::ColorBars, "audience");
        QVERIFY(!mediaTile(window, cross)->property("tooltip").toString().contains("Click"));
    }

    // A list row runs the same actions as a tile, and shows the details that a tile has in its tooltip.
    void aListRowTakesTheSameClicksAsATile()
    {
        const QString longName = QStringLiteral("A very long name for a background loop that no narrow pane can show in one line.png");
        const QString cross = importImage("Cross"), loop = importStill(longName);
        settings()->setView(MediaPaneSettings::List);
        QQuickWindow *window = liveOperatorWindow();
        QObject *menu = window->findChild<QObject *>("mediaTileMenu");
        QVERIFY(menu);

        QQuickItem *row = mediaTile(window, cross);
        QCOMPARE(row->width(), item(window, "mediaGrid")->width());
        QQuickItem *details = findItem(row, "libraryTileDetails");
        QVERIFY(details && details->isVisible());
        QCOMPARE(details->property("text").toString(), QStringLiteral("16 × 9"));
        const QQuickItem *picture = findItem(row, "libraryTilePicture");
        QCOMPARE(QSizeF(picture->width(), picture->height()), QSizeF(57, 32));   // small, beside the text
        QVERIFY(details->mapToItem(row, QPointF()).x() > picture->mapToItem(row, QPointF(57, 0)).x());
        const QString hint = QStringLiteral("Click to put it on screen");
        QCOMPARE(row->property("tooltip").toString(), hint);   // the row shows everything else
        QCOMPARE(mediaTile(window, loop)->property("tooltip").toString(), longName + "\n" + hint);

        rightClick(window, row);
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(menu->property("assetId").toString(), cross);
        QCOMPARE(m_live->backgroundId(), QString());
        QVERIFY(QMetaObject::invokeMethod(menu, "dismiss"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        click(window, row);
        QCOMPARE(m_live->backgroundId(), cross);
        QVERIFY(row->property("isSelected").toBool());
    }

    // A name that looks like markup shows as it is, in the row and in the tooltip.
    void aNameWithMarkupShowsAsWritten()
    {
        const QString name = QStringLiteral("Loop <b> blue background for the Easter service, wide crop.png");
        const QString loop = importStill(name);
        settings()->setView(MediaPaneSettings::List);
        QQuickWindow *window = liveOperatorWindow();
        // In Show mode the tooltip also says what a click does.
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QQuickItem *row = mediaTile(window, loop);
        QCOMPARE(row->property("tooltip").toString(), name);
        const QObject *tooltip = row->findChild<QObject *>("libraryTileTooltip");
        QVERIFY(tooltip);
        const auto *content = tooltip->property("contentItem").value<QQuickItem *>();
        QVERIFY(content && !content->childItems().isEmpty());
        for (const QQuickItem *text : {findItem(row, "libraryTileCaption"), content->childItems().first()}) {
            QVERIFY(text);
            QCOMPARE(text->property("text").toString(), name);
            // Markup would leave out the tag, and the text would be narrower.
            const qreal written = QFontMetricsF(text->property("font").value<QFont>()).horizontalAdvance(name);
            QCOMPARE_LT(std::abs(text->implicitWidth() - written), 3.0);
        }
    }

    // When the tiles move, the selected file stays visible if it was visible before. Otherwise the
    // file at the top stays visible.
    void switchingTheViewKeepsTheSelectedFileInSight()
    {
        const QString loops = playlists()->add("Loops", importStills(48));
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));   // a click in Show takes it live
        openPlaylist(window, loops);
        QQuickItem *grid = item(window, "mediaGrid");
        // findMediaTile searches from the first tile. The grid drops that tile when it's far out of view.
        const auto tileAt = [&](int index) {
            return findItem(window->contentItem(), QStringLiteral("mediaTile%1").arg(index));
        };
        const auto inSight = [&](int index) {
            const QQuickItem *tile = tileAt(index);
            if (!tile)
                return false;
            const QRectF shape = tile->mapRectToItem(grid, QRectF(0, 0, tile->width(), tile->height()));
            return shape.top() > -1 && shape.bottom() < grid->height() + 1;
        };
        const auto scrollTo = [&](qreal y) { grid->setProperty("contentY", grid->property("originY").toReal() + y); };
        QTRY_VERIFY(grid->property("contentHeight").toReal() > grid->height() * 2);
        scrollTo(grid->property("cellHeight").toReal() * 14);
        QTRY_VERIFY(inSight(31));
        click(window, tileAt(31));
        QVERIFY(tileAt(31)->property("isSelected").toBool());

        click(window, "mediaViewList");
        QTRY_VERIFY(inSight(31));
        click(window, "mediaViewGrid");
        QTRY_VERIFY(inSight(31));
        click(window, "mediaZoomIn");
        QCOMPARE(grid->property("columns").toInt(), 1);
        QTRY_VERIFY(inSight(31));
        click(window, "mediaZoomOut");
        QCOMPARE(grid->property("columns").toInt(), 2);

        scrollTo(0);
        QTRY_VERIFY(inSight(0));
        QVERIFY(!inSight(31));
        scrollTo(grid->property("cellHeight").toReal() * 2);
        click(window, "mediaViewList");
        QTRY_VERIFY(inSight(4));   // it was at the top
        QVERIFY(!inSight(3));
        // The same applies far down the grid, where the grid has already dropped its first tiles.
        for (const int row : {5, 9, 16}) {
            click(window, "mediaViewGrid");
            scrollTo(grid->property("cellHeight").toReal() * row);
            click(window, "mediaViewList");
            QTRY_VERIFY2(inSight(row * 2), qPrintable(QString::number(row)));
            QVERIFY2(!inSight(row * 2 - 1), qPrintable(QString::number(row)));
        }
        const qreal scrolled = grid->property("contentY").toReal() + 10;
        grid->setProperty("contentY", scrolled);
        click(window, "mediaViewList");   // it's on already, so nothing moves
        QCOMPARE(grid->property("contentY").toReal(), scrolled);
        QCOMPARE(m_live->backgroundId(), QString());
    }

private:
    MediaPaneSettings *settings() const
    {
        return m_engine->singletonInstance<MediaPaneSettings *>("Visualis.Ui", "MediaPaneSettings");
    }

    // Imports `count` one-color images, named "Still 00.png" and up, and returns their ids.
    QStringList importStills(int count)
    {
        QStringList files;
        for (int i = 0; i < count; ++i)
            files << importStill(QStringLiteral("Still %1.png").arg(i, 2, 10, QLatin1Char('0')),
                                 QColor::fromHsv(i * 7, 255, 255));
        return files;
    }

    // Lets the thumbnails load when a person will look at the snapshots.
    static void waitForPictures()
    {
        if (qEnvironmentVariableIsSet("VISUALIS_SNAPSHOT_DIR"))
            QTest::qWait(500);
    }

    static bool trigger(QObject *menu, const QString &entry)
    {
        QQuickItem *found = popupItem(menu, entry);
        return found && found->isEnabled() && QMetaObject::invokeMethod(found, "triggered");
    }

    // Waits for the NameDialog to open, types `name` and accepts it.
    static bool giveName(QObject *dialog, const QString &name)
    {
        return QTest::qWaitFor([&] { return dialog->property("opened").toBool(); })
               && dialog->findChild<QObject *>("nameField")->setProperty("text", name)
               && QMetaObject::invokeMethod(dialog, "accept");
    }

    static QString openPlaylistName(QQuickWindow *window)
    {
        return item(window, "mediaPlaylistButton")->property("text").toString();
    }

    // Returns the names of the files in the media grid, in order.
    static QStringList shownMedia(QQuickWindow *window)
    {
        QStringList names;
        for (const QVariant &asset : item(window, "mediaGrid")->property("files").toList())
            names << asset.toMap().value("name").toString();
        return names;
    }
};

QTEST_MAIN(MediaPaneTest)
#include "tst_mediapane.moc"

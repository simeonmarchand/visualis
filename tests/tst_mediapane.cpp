#include "operatorharness.h"

#include "library/library.h"
#include "library/medialibrary.h"
#include "library/mediaplaylists.h"

#include <QImage>
#include <QSignalSpy>

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests for the media pane's playlists (#419): each entry point, and dragging a tile within a
// playlist. tst_mediaplaylists covers the edits, and tst_sidebar covers dragging into the service.
class MediaPaneTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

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
            QVERIFY2(!popupItem(menu, entry)->isVisible(), qPrintable(entry));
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

    // Dragging a tile onto another moves it to that place. The grid keeps its scroll position.
    void draggingATileReordersThePlaylist()
    {
        QStringList files;
        for (int i = 0; i < 24; ++i)
            files << importStill(QStringLiteral("Still %1.png").arg(i, 2, 10, QLatin1Char('0')), QColor::fromHsv(i * 14, 255, 255));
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
            if (from == 0 && showsPlace)
                snapshot(window, "media-playlist-drag");
            QTest::mouseRelease(window, Qt::LeftButton, {}, end);
            return showsPlace;
        };

        QTest::qWait(qEnvironmentVariableIsSet("VISUALIS_SNAPSHOT_DIR") ? 500 : 0);   // for the thumbnails
        snapshot(window, "media-playlist");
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

private:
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

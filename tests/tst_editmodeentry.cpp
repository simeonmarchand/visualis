#include "library/songeditor.h"
#include "operatorharness.h"
#include "service/servicestore.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Cmd+2 (#182): Edit always shows the picked song's editing tools, or an empty state that says
// what to do. The pick is whichever the operator made last: a library song in the sidebar or
// search, or a song item in the service. Cmd+3 opens Reflow on that pick the same way (#185).
class EditModeEntryTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void aLibrarySongPickedOpensInEdit()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kSong1Item));
        pickLibrarySong(m_songIds[1]);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
    }

    // Planning Center services are what the church runs from: nothing picked in the library.
    void aServiceSongItemOpensInEdit()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kSong2Item));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
    }

    // #185: Reflow (Cmd+3) opens the service song item picked, as Edit does.
    void aServiceSongItemOpensInReflow()
    {
        QQuickWindow *window = serviceWindow();
        pickLibrarySong(m_songIds[0]);   // an older library pick doesn't win
        QVERIFY(pickRow(window, kSong2Item));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        QVERIFY(reflowShows(window, m_songIds[1]));
    }

    // In Reflow the sidebar stays, and picking a service song item there opens it, as picking
    // a library song does.
    void aServiceSongItemPickedInReflowOpensThere()
    {
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        QVERIFY(reflowShows(window, m_songIds[0]));
        QVERIFY(pickRow(window, kSong2Item));
        QVERIFY(reflowShows(window, m_songIds[1]));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);   // and Edit stays on it
        QVERIFY(toolsShowFor(window, m_songIds[1]));
    }

    // Smoke test for the Show-mode header's Edit… button opening Edit on that song.
    void headerEditButtonOpensEdit()
    {
        QQuickWindow *window = serviceWindow();
        QQuickItem *button = item(window, QStringLiteral("gridEdit%1").arg(kSong1Item));
        QTRY_VERIFY(button->isVisible() && button->width() > 0 && button->height() > 0);
        click(window, button);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
    }

    // Coming back to the song already open keeps what was selected in it.
    void backToTheSameServiceSongKeepsTheSelection()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kSong2Item));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
        const QString key = session(window)->previewSlides().value(1).toMap().value("key").toString();
        QVERIFY(!key.isEmpty());
        session(window)->selectSlide(key, false);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
        QCOMPARE(session(window)->selectedKeys(), QStringList{key});
    }

    // A song that failed to open isn't "nothing open": the reason stays through another mode.
    void aFailedOpenKeepsItsReasonThroughAnotherMode()
    {
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[1]));
        QVERIFY(session(window)->deleteSong());
        QVERIFY(pickRow(window, kSong1Item));
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[1]));   // Edit… on its item
        const QString reason = "That song is no longer in the library. Return to Show or press ⌘F to search.";
        QVERIFY(emptyStateShows(window, reason));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("reflow"));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(emptyStateShows(window, reason));
    }

    // #578: Edit marks the live slide as Show does, and says above the canvas that the song is on screen.
    // A song that isn't live has neither. Going live and clearing change only the marks. The strip keeps
    // its rows and the canvas doesn't move.
    void editMarksTheLiveSlide()
    {
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QQuickItem *shell = item(window, "slideEditorShell");
        QQuickItem *list = findItem(shell, "editSlideList");
        QQuickItem *bar = findItem(shell, "canvasOnScreenBar");
        QQuickItem *artboard = findItem(shell, "editSlideArtboard");
        QVERIFY(list && bar && artboard);
        QTRY_VERIFY(placedItem(list, 1));
        const QPointer<QQuickItem> row = placedItem(list, 1);
        QQuickItem *badge = findItem(row, "stripLive");
        QVERIFY(badge);
        QTRY_VERIFY(artboard->width() > 0);
        const QRectF canvasBefore = artboard->mapRectToScene(artboard->boundingRect());
        QVERIFY(!badge->isVisible());
        QVERIFY(!bar->isVisible());

        QVERIFY(m_services->goLive(kSong1Item, 1));
        QTRY_VERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("LIVE"));
        QVERIFY(bar->isVisible());
        QCOMPARE(bar->property("text").toString(), QStringLiteral("On screen now"));
        QVERIFY(!findItem(placedItem(list, 0), "stripLive")->isVisible());
        // The bar is in the space above the slide, not on the slide.
        QVERIFY(bar->mapRectToScene(bar->boundingRect()).bottom() <= canvasBefore.top());

        // A click on the bar reaches the canvas under it, which clears the selection.
        session(window)->selectSlide(session(window)->previewSlides().value(1).toMap().value("key").toString(), false);
        click(window, bar);
        QTRY_VERIFY(session(window)->selectedKeys().isEmpty());

        m_live->clearText();
        QTRY_COMPARE(badge->property("text").toString(), QStringLiteral("CLEARED"));
        QCOMPARE(bar->property("text").toString(), QStringLiteral("Live, but cleared"));
        m_live->goToBlack();
        QTRY_COMPARE(badge->property("text").toString(), QStringLiteral("BLACK"));
        QCOMPARE(bar->property("text").toString(), QStringLiteral("Live, but black"));

        QVERIFY(m_services->goLive(kSong2Item, 1));
        QTRY_VERIFY(!badge->isVisible());
        QVERIFY(!bar->isVisible());
        QVERIFY(row);
        QCOMPARE(placedItem(list, 1), row.data());
        QCOMPARE(artboard->mapRectToScene(artboard->boundingRect()), canvasBefore);
    }

    void nothingPickedSaysWhatToDo()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(emptyStateShows(window, kNoSong));
    }

    void afterDeletingTheSongCmd2SaysWhatToDo()
    {
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QVERIFY(session(window)->deleteSong());
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(emptyStateShows(window, kNoSong));
    }

    // The view never goes stale: switching back and forth, the tools are there, laid out.
    void switchingBackAndForthKeepsTheTools()
    {
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        for (int i = 0; i < 3; ++i) {
            QVERIFY(toolsShowFor(window, m_songIds[0]));
            QTest::keyClick(window, Qt::Key_1 + (i % 3), Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        }
        QVERIFY(toolsShowFor(window, m_songIds[0]));
    }

    // These tests check the C++ behavior that the entry points rely on, with no window.

    // ServiceList gives Cmd+2 and Cmd+3 the song of the selected item, or "" if the item
    // isn't a song.
    void aServiceItemNamesItsSongOnlyIfItIsASong_data()
    {
        QTest::addColumn<int>("index");
        QTest::addColumn<int>("song");   // index into m_songIds, -1: none
        QTest::newRow("song") << kSong1Item << 0;
        QTest::newRow("header") << kHeaderItem << -1;
        QTest::newRow("placeholder") << kPlaceholderItem << -1;
        QTest::newRow("media") << kMediaItem << -1;
        QTest::newRow("song in its own order") << kSong2CustomItem << 1;
    }
    void aServiceItemNamesItsSongOnlyIfItIsASong()
    {
        QFETCH(int, index);
        QFETCH(int, song);
        sundayService();
        m_services->pick(index);
        QVERIFY(m_services->inGrid());
        QCOMPARE(m_services->selectedSongId(), song < 0 ? QString() : m_songIds[song]);
    }

    // #175: a song item in a service the operator is viewing while a different service runs.
    void aSongItemInAViewedServiceNamesItsSong()
    {
        sundayService();
        QVERIFY(m_services->goLive(kSong1Item));
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->addSong(m_songIds[1]));
        m_services->pick(0);
        QVERIFY(m_live->liveServiceId() != QUuid::fromString(m_services->openId()));
        QVERIFY(m_services->inGrid());
        QCOMPARE(m_services->selectedSongId(), m_songIds[1]);
    }

    // Only operatorPicked replaces the song open in Edit. When the service itself moves the
    // selection onto a song item, it emits only itemPicked. This happens when the live service
    // opens again, when a re-import lands, and when search adds a song.
    void onlyTheOperatorsPickIsAPick_data()
    {
        QTest::addColumn<QString>("move");
        QTest::addColumn<bool>("picked");
        QTest::newRow("the operator picks a song item") << "pick" << true;
        QTest::newRow("reopen the live service") << "reopen" << false;
        QTest::newRow("re-import lands") << "reimport" << false;
        QTest::newRow("search adds a song") << "add" << false;
    }
    void onlyTheOperatorsPickIsAPick()
    {
        QFETCH(QString, move);
        QFETCH(bool, picked);
        sundayService();
        const QString song3 = makeSongs({"Song 3"}).value(0);
        QVERIFY(m_services->goLive(kSong2Item));
        const QString service = m_services->openId();
        QSignalSpy moved(m_services, &ServiceList::itemPicked);
        QSignalSpy operatorPicked(m_services, &ServiceList::operatorPicked);
        if (move == "pick")
            m_services->pick(kSong1Item);
        else if (move == "reopen")
            QVERIFY(m_services->openService(service));
        else if (move == "reimport")
            QVERIFY(m_services->openAdded(service));
        else
            QVERIFY(m_services->addSong(song3));   // what SearchPanel.add calls for a song
        QVERIFY(!moved.isEmpty());
        QVERIFY(m_services->inGrid() && !m_services->selectedSongId().isEmpty());
        QCOMPARE(!operatorPicked.isEmpty(), picked);
    }

    // So Edit opens the song and reports that it's gone, instead of opening an earlier pick or
    // saying no song is selected. tst_songeditor's aSongThatsGoneIsReported tests that report.
    void aSongItemStillNamesItsDeletedSong()
    {
        sundayService();
        QVERIFY(m_songs->removeSong(m_songIds[1]));
        m_services->pick(kSong2Item);
        QVERIFY(m_services->inGrid());
        QCOMPARE(m_services->selectedSongId(), m_songIds[1]);
    }

    // #505: Edit/Reflow pick decisions run in C++ on ServiceList with no window.
    void editTargetUsesUpServicePicksAndIgnoresStaleHighlights()
    {
        sundayService();
        const QVariantMap none{{"kind", QString()}, {"id", QString()}};
        const auto songTarget = [](const QString &id) {
            return QVariantMap{{"kind", QStringLiteral("song")}, {"id", id}};
        };

        // Picking a service song after a library song opens the service song, and uses up the pick.
        pickLibrarySong(m_songIds[0]);
        m_services->pick(kSong2Item);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), songTarget(m_songIds[1]));
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);   // already consumed

        // A pick consumed by Reflow (takeOperatorPick) is used up; a later live highlight on it
        // does not reopen it when switching back to Edit or Reflow.
        m_services->pick(kSong2Item);
        QCOMPARE(m_services->takeOperatorPick(), songTarget(m_songIds[1]));
        pickLibrarySong(m_songIds[0]);
        QVERIFY(m_services->goLive(kSong2Item));
        QCOMPARE(m_services->selectedIndex(), kSong2Item);
        QVERIFY(m_services->inGrid());
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);
        QCOMPARE(m_services->takeEditTarget("reflow", "show", true, true), none);

        // A pick is also consumed when Edit opens on a library song picked after it.
        m_services->pick(kSong2Item);
        pickLibrarySong(m_songIds[0]);   // leaves inGrid() false
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);
        QVERIFY(m_services->goLive(kSong2Item));
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);

        // Explicit open (Edit… / search) clears any pending pick; returning from Show, Reflow, or
        // Theme keeps the opened song even if live or reopen highlights another service song.
        m_services->pick(kSong2Item);
        m_services->clearEditPick();
        QCOMPARE(m_services->takeEditTarget("edit", "reflow", true, true), none);
        QCOMPARE(m_services->takeEditTarget("edit", "theme", true, true), none);
        QVERIFY(m_services->openService(m_services->openId()));   // reopen emits itemPicked, not operatorPicked
        QVERIFY(m_services->inGrid() && m_services->selectedIndex() == kSong2Item);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);

        // A fresh pick after editing opens the new pick.
        m_services->pick(kSong2Item);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), songTarget(m_songIds[1]));
    }

    // A right-click in the sidebar means its item for Edit too, as a click does, but Show doesn't scroll to it (#570).
    void aRightClickPicksItsItemForEdit()
    {
        sundayService();
        const QVariantMap none{{"kind", QString()}, {"id", QString()}};
        m_services->pick(kSong1Item);
        const QSignalSpy shown(m_services, &ServiceList::itemPicked);   // Show scrolls on these two
        const QSignalSpy picked(m_services, &ServiceList::operatorPicked);
        m_services->selectForMenu(kSong2Item);
        QCOMPARE(m_services->selectedIndex(), kSong2Item);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true),
                 (QVariantMap{{"kind", QStringLiteral("song")}, {"id", m_songIds[1]}}));

        m_services->pick(kSong1Item);
        const qsizetype before = shown.size();
        m_services->selectForMenu(kMediaItem);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);
        QCOMPARE(shown.size(), before);
        QCOMPARE(picked.size(), 1);   // the pick() above
    }

    // #505: non-song items, empty/failed sessions, non-editor transitions, and unavailable views.
    void editTargetHandlesNonSongsEmptySessionAndModeGuards()
    {
        sundayService();
        const QVariantMap none{{"kind", QString()}, {"id", QString()}};
        const auto songTarget = [](const QString &id) {
            return QVariantMap{{"kind", QStringLiteral("song")}, {"id", id}};
        };

        // Non-song items never become a song target and overwrite an earlier song pick.
        m_services->pick(kSong2Item);
        m_services->pick(kMediaItem);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);
        m_services->select(kSong2Item);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);
        m_services->pick(kMediaItem);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, false), none);

        // With nothing open (hasSongOpen == false), a grid highlight opens even without an operator
        // pick; with a song open or a failed open (hasSongOpen == true), it does not.
        m_services->select(kSong1Item);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, false), songTarget(m_songIds[0]));

        // Non-editor switches and same-mode calls leave pending picks untouched.
        m_services->pick(kSong2Item);
        QCOMPARE(m_services->takeEditTarget("show", "show", true, true), none);
        QCOMPARE(m_services->takeEditTarget("theme", "show", true, true), none);
        QCOMPARE(m_services->takeEditTarget("edit", "edit", true, true), none);
        QCOMPARE(m_services->takeEditTarget("edit", "show", false, true), none);   // unavailable view
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), songTarget(m_songIds[1]));
    }

    // #505: scripture reading picks open in Edit/Reflow only while still selected in the grid, and
    // switching services or libraries clears pending picks.
    void editTargetTracksReadingPicksAndClearsOnLibraryChange()
    {
        sundayService();
        ServiceStore store(*m_songs->library());
        std::optional<Service> s = store.load(QUuid::fromString(m_services->openId()));
        QVERIFY(s);
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        reading.title = QStringLiteral("John 3:16");
        reading.body = QStringLiteral("John 3:16");
        s->items << reading;
        QVERIFY(store.save(*s).ok);
        QVERIFY(m_services->openService(m_services->openId()));
        const int readingIndex = int(s->items.size()) - 1;
        const QString readingId = reading.id.toString(QUuid::WithoutBraces);

        const QVariantMap none{{"kind", QString()}, {"id", QString()}};
        const QVariantMap readingTarget{{"kind", QStringLiteral("reading")}, {"id", readingId}};

        m_services->pick(readingIndex);
        QCOMPARE(m_services->selectedReadingId(), readingId);
        QCOMPARE(m_services->takeEditTarget("edit", "show", false, true), none);   // unavailable leaves pick
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), readingTarget);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);   // consumed

        // If selection moved away before switching modes, the stale reading pick does not open.
        m_services->pick(readingIndex);
        m_services->select(kSong1Item);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);

        // Showing a library song hides the service grid, so a pending reading pick does not open
        // and is consumed.
        m_services->pick(readingIndex);
        pickLibrarySong(m_songIds[0]);
        QVERIFY(!m_services->inGrid());
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);
        m_services->select(readingIndex);
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true), none);

        // In Reflow, takeOperatorPick returns the reading pick immediately and consumes it.
        m_services->pick(readingIndex);
        QCOMPARE(m_services->takeOperatorPick(), readingTarget);
        QCOMPARE(m_services->takeOperatorPick(), none);

        // Switching to a different service clears any pending pick.
        m_services->pick(kSong1Item);
        QVERIFY(m_services->createService(QStringLiteral("Next Sunday")));
        QCOMPARE(m_services->takeOperatorPick(), none);

        // Switching libraries clears any pending pick.
        QVERIFY(m_services->openService(s->id.toString(QUuid::WithoutBraces)));
        m_services->pick(kSong1Item);
        QTemporaryDir otherLib;
        QVERIFY(otherLib.isValid());
        QVERIFY(m_songs->openLibrary(otherLib.path()));
        QCOMPARE(m_services->takeOperatorPick(), none);
    }

private:
    static constexpr int kSong1Item = 0;
    static constexpr int kHeaderItem = 1;
    static constexpr int kPlaceholderItem = 2;
    static constexpr int kMediaItem = 3;
    static constexpr int kSong2Item = 4;
    static constexpr int kSong2CustomItem = 5;

    // Uses sundayService(), with the window active in Show.
    QQuickWindow *serviceWindow()
    {
        sundayService();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        return window;
    }

    // Song 1, a header, a song placeholder, a media item, Song 2, and Song 2 again with its
    // groups in Planning Center's order. The service is open, and nothing is selected in it or
    // in the library.
    void sundayService()
    {
        m_songIds = makeSongs({"Song 1", "Song 2"});
        Service s;
        s.title = "Sunday";
        const auto add = [&s](ServiceItem::Kind kind, const QString &title, const QUuid &ref = {}) {
            ServiceItem it;
            it.id = QUuid::createUuid();
            it.kind = kind;
            it.title = title;
            it.ref = ref;
            s.items << it;
        };
        add(ServiceItem::Kind::Song, "Song 1", QUuid::fromString(m_songIds[0]));
        add(ServiceItem::Kind::Header, "Welcome");
        add(ServiceItem::Kind::Placeholder, "Unknown Song");
        add(ServiceItem::Kind::Media, "Countdown", QUuid::createUuid());
        add(ServiceItem::Kind::Song, "Song 2", QUuid::fromString(m_songIds[1]));
        add(ServiceItem::Kind::Song, "Song 2", QUuid::fromString(m_songIds[1]));
        s.items.last().customSequence = {"Chorus", "Verse 1", "Chorus"};
        if (!ServiceStore(*m_songs->library()).save(s).ok || !m_services->openAdded(s.id.toString(QUuid::WithoutBraces)))
            qFatal("couldn't open the test service");
        m_songs->select(QString());
        m_services->select(-1);
    }

    // As the sidebar's song list does.
    void pickLibrarySong(const QString &id)
    {
        m_songs->select(id);
        m_services->showLibrarySong();
    }

    static QQuickItem *editView(QQuickWindow *window) { return item(window, "editView"); }
    static SongEditor *session(QQuickWindow *window)
    {
        return editView(window)->property("session").value<SongEditor *>();
    }
    static QQuickItem *inEdit(QQuickWindow *window, const QString &name)
    {
        QQuickItem *found = findItem(editView(window), name);
        if (!found)
            qFatal("no item %s in Edit", qPrintable(name));
        return found;
    }

    // Edit on that song, with its slide strip and inspector laid out.
    [[nodiscard]] static bool toolsShowFor(QQuickWindow *window, const QString &songId)
    {
        const QList<QQuickItem *> tools{inEdit(window, "slideStrip"), inEdit(window, "editInspector")};
        const auto showing = [](QQuickItem *tool) { return tool->isVisible() && tool->width() > 0 && tool->height() > 0; };
        const bool shown = QTest::qWaitFor([&] {
            return window->property("mode").toString() == "edit" && session(window)->songId() == songId
                   && std::all_of(tools.begin(), tools.end(), showing);
        }, 2000);
        if (!shown)
            qWarning("mode %s, editing \"%s\" (wanted \"%s\"), strip showing %d, inspector showing %d",
                     qPrintable(window->property("mode").toString()), qPrintable(session(window)->songId()),
                     qPrintable(songId), showing(tools[0]), showing(tools[1]));
        return shown;
    }

    // Reflow on that song, its lyrics in the text.
    [[nodiscard]] static bool reflowShows(QQuickWindow *window, const QString &songId)
    {
        QQuickItem *text = findItem(item(window, "reflowView"), "lyricsText");
        const bool shown = QTest::qWaitFor([&] {
            return window->property("mode").toString() == "reflow" && session(window)->songId() == songId
                   && text->isVisible() && text->property("text").toString() == session(window)->lyrics();
        }, 2000);
        if (!shown)
            qWarning("mode %s, editing \"%s\" (wanted \"%s\")", qPrintable(window->property("mode").toString()),
                     qPrintable(session(window)->songId()), qPrintable(songId));
        return shown;
    }

    static QString emptyText(QQuickWindow *window) { return inEdit(window, "pickASong")->property("text").toString(); }

    static constexpr const char *kNoSong = "No song selected — return to Show or press ⌘F to search";

    // Edit, no song, and a visible prompt saying what to do.
    [[nodiscard]] static bool emptyStateShows(QQuickWindow *window, const QString &text)
    {
        QQuickItem *prompt = inEdit(window, "pickASong");
        const bool shown = QTest::qWaitFor([&] {
            return window->property("mode").toString() == "edit" && !session(window)->loaded()
                   && prompt->isVisible() && prompt->width() > 0 && emptyText(window) == text;
        }, 2000);
        if (!shown)
            qWarning("mode %s, loaded %d, prompt visible %d: \"%s\"", qPrintable(window->property("mode").toString()),
                     session(window)->loaded(), prompt->isVisible(), qPrintable(emptyText(window)));
        return shown;
    }

    QStringList m_songIds;
};

QTEST_MAIN(EditModeEntryTest)
#include "tst_editmodeentry.moc"

#include "library/songeditor.h"
#include "operatorharness.h"
#include "service/servicestore.h"

#include <QStyleHints>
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

    // A song item Reflow opened is a pick used up: a library song opened after it stays when
    // the live item later moves the grid's highlight back onto that item.
    void aPickReflowOpenedIsUsedUp_data()
    {
        QTest::addColumn<int>("back");
        QTest::newRow("to Edit") << int(Qt::Key_2);
        QTest::newRow("to Reflow") << int(Qt::Key_3);
    }
    void aPickReflowOpenedIsUsedUp()
    {
        QFETCH(int, back);
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        QVERIFY(pickRow(window, kSong2Item));
        QVERIFY(reflowShows(window, m_songIds[1]));
        pickLibrarySong(m_songIds[0]);
        QVERIFY(reflowShows(window, m_songIds[0]));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QVERIFY(m_services->goLive(kSong2Item));
        QTRY_VERIFY(m_services->inGrid() && m_services->selectedIndex() == kSong2Item);
        QTest::keyClick(window, Qt::Key(back), Qt::ControlModifier);
        if (back == Qt::Key_2)
            QVERIFY(toolsShowFor(window, m_songIds[0]));
        else
            QVERIFY(reflowShows(window, m_songIds[0]));
    }

    void aServiceSongItemPickedAfterALibrarySongOpensTheItem()
    {
        QQuickWindow *window = serviceWindow();
        pickLibrarySong(m_songIds[0]);
        QVERIFY(pickRow(window, kSong2Item));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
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

    // Back from Reflow or Theme, Edit stays on the song being edited: the grid's selection
    // (often the live song) isn't what the operator opened with Edit… or search.
    void backFromAnotherModeEditKeepsItsSong_data()
    {
        QTest::addColumn<int>("via");
        QTest::newRow("reflow") << int(Qt::Key_3);
        QTest::newRow("theme") << int(Qt::Key_4);
    }
    void backFromAnotherModeEditKeepsItsSong()
    {
        QFETCH(int, via);
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kSong2Item));
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        const QString key = session(window)->previewSlides().value(1).toMap().value("key").toString();
        QVERIFY(!key.isEmpty());
        session(window)->selectSlide(key, false);
        QTest::keyClick(window, Qt::Key(via), Qt::ControlModifier);
        QVERIFY(window->property("mode").toString() != "edit");
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QCOMPARE(session(window)->selectedKeys(), QStringList{key});
    }

    // From Show too, the song opened with Edit… or search stays: the grid's highlight is only
    // what the operator picked before, or where the live item or the service moved it since.
    // The service moving it emits itemPicked, which Edit must ignore (a1fde0f).
    void showAndBackKeepsTheSongOpened_data()
    {
        QTest::addColumn<QString>("open");
        QTest::addColumn<QString>("highlight");
        QTest::newRow("search, after a pick") << "search" << "pick";
        QTest::newRow("Edit…, after a pick") << "button" << "pick";
        QTest::newRow("search, live moved the highlight") << "search" << "live";
        QTest::newRow("search, the live service reopened") << "search" << "reopen";
    }
    void showAndBackKeepsTheSongOpened()
    {
        QFETCH(QString, open);
        QFETCH(QString, highlight);
        QQuickWindow *window = serviceWindow();
        if (highlight == "pick")
            QVERIFY(pickRow(window, kSong2Item));
        if (open == "search") {
            const QVariantMap row{{"group", "songs"}, {"data", QVariantMap{{"id", m_songIds[0]}}}};
            QMetaObject::invokeMethod(window->findChild<QObject *>("searchPanel"), "openResult", Q_ARG(QVariant, row));
        } else {
            // The header's Edit… (scrolled out of view by the selection), through the grid's wiring.
            QMetaObject::invokeMethod(item(window, QStringLiteral("gridHeader%1").arg(kSong1Item)), "editRequested",
                                      Q_ARG(QString, m_songIds[0]));
        }
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        const QString key = session(window)->previewSlides().value(1).toMap().value("key").toString();
        QVERIFY(!key.isEmpty());
        session(window)->selectSlide(key, false);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        if (highlight != "pick") {
            QVERIFY(m_services->goLive(kSong2Item));
            QTRY_COMPARE(m_services->selectedIndex(), kSong2Item);
            QVERIFY(m_services->inGrid());
        }
        if (highlight == "reopen") {
            QSignalSpy moved(m_services, &ServiceList::itemPicked);
            QVERIFY(m_services->openService(m_services->openId()));
            QVERIFY(!moved.isEmpty());
            QVERIFY(m_services->inGrid() && m_services->selectedIndex() == kSong2Item);
        }
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QCOMPARE(session(window)->selectedKeys(), QStringList{key});
    }

    // A song item picked in the service after that is a new pick, and opens.
    void aPickAfterEditingOpensThePick()
    {
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QVERIFY(pickRow(window, kSong2Item));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
    }

    // A pick is used up once Edit opens, whatever it opened: here a library song picked after
    // it. Live moving the highlight back onto the picked item later isn't a new pick.
    void aPickIsUsedUpWhenEditOpens()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kSong2Item));
        pickLibrarySong(m_songIds[0]);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QVERIFY(m_services->goLive(kSong2Item));
        QTRY_VERIFY(m_services->inGrid() && m_services->selectedIndex() == kSong2Item);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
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

    // The media item is the test case for every item that isn't a song.
    // aServiceItemNamesItsSongOnlyIfItIsASong tests which items those are, without a window.
    void aNonSongItemKeepsTheLastSongEdited()
    {
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QVERIFY(pickRow(window, kMediaItem));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
    }

    void aNonSongItemWithNothingEditedSaysWhatToDo()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kMediaItem));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(emptyStateShows(window, kNoSong));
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

    // A click on item `index`'s row in the sidebar: the operator picking it.
    [[nodiscard]] bool pickRow(QQuickWindow *window, int index)
    {
        // Not a double-click with the test's last click there, which doesn't select.
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        // Looked up after the wait: the sidebar rebuilds its rows whenever they
        // change, so a row found before it could be deleted by now (#268).
        QQuickItem *list = item(window, "serviceItems");
        QQuickItem *row = waitForPlacedNamed(list, QStringLiteral("serviceItem%1").arg(index));
        if (!row)
            return false;
        // Scroll it into view, however tall the list is. A menu bar drawn in the window takes up
        // some of the height.
        const QRectF inList = row->mapRectToItem(list, QRectF(0, 0, row->width(), row->height()));
        if (const qreal below = inList.bottom() - list->height(); below > 0)
            list->setProperty("contentY", list->property("contentY").toReal() + below);
        else if (inList.top() < 0)
            list->setProperty("contentY", list->property("contentY").toReal() + inList.top());
        click(window, row);
        return QTest::qWaitFor([&] { return m_services->selectedIndex() == index && m_services->inGrid(); }, 2000);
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

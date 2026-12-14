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

    // Planning Center's group order for the day (customSequence) doesn't stop the song opening.
    void aServiceSongItemInItsOwnOrderOpensInEdit()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kSong2CustomItem));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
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
    // what the operator picked before, or where the live item went since.
    void showAndBackKeepsTheSongOpened_data()
    {
        QTest::addColumn<QString>("open");
        QTest::addColumn<bool>("pickFirst");
        QTest::newRow("search, after a pick") << "search" << true;
        QTest::newRow("Edit…, after a pick") << "button" << true;
        QTest::newRow("search, live moved the highlight") << "search" << false;
    }
    void showAndBackKeepsTheSongOpened()
    {
        QFETCH(QString, open);
        QFETCH(bool, pickFirst);
        QQuickWindow *window = serviceWindow();
        if (pickFirst)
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
        if (!pickFirst) {
            QVERIFY(m_services->goLive(kSong2Item));
            QTRY_COMPARE(m_services->selectedIndex(), kSong2Item);
            QVERIFY(m_services->inGrid());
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

    // The service's own moves of the selection aren't the operator's pick: opening the live
    // service again or a re-import landing (both select the live item), an item added.
    void theServicesOwnSelectionKeepsTheSongOpened_data()
    {
        QTest::addColumn<QString>("move");
        QTest::newRow("reopen the live service") << "reopen";
        QTest::newRow("re-import lands") << "reimport";
        QTest::newRow("search adds a song") << "add";
    }
    void theServicesOwnSelectionKeepsTheSongOpened()
    {
        QFETCH(QString, move);
        QQuickWindow *window = serviceWindow();
        const QString song3 = makeSongs({"Song 3"}).value(0);
        QVERIFY(m_services->goLive(kSong2Item));
        QObject *search = window->findChild<QObject *>("searchPanel");
        const QVariantMap song1Row{{"group", "songs"}, {"data", QVariantMap{{"id", m_songIds[0]}}}};
        QMetaObject::invokeMethod(search, "openResult", Q_ARG(QVariant, song1Row));
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        const QString key = session(window)->previewSlides().value(1).toMap().value("key").toString();
        QVERIFY(!key.isEmpty());
        session(window)->selectSlide(key, false);
        const QString service = m_services->openId();
        QSignalSpy moved(m_services, &ServiceList::itemPicked);
        if (move == "reopen") {
            QVERIFY(m_services->openService(service));
        } else if (move == "reimport") {
            QVERIFY(m_services->openAdded(service));
        } else {
            const QVariantMap song3Row{{"group", "songs"}, {"data", QVariantMap{{"id", song3}}}};
            QMetaObject::invokeMethod(search, "add", Q_ARG(QVariant, song3Row));
        }
        QVERIFY(!moved.isEmpty());   // the selection moved, onto a song item
        QVERIFY(m_services->inGrid() && !m_services->selectedSongId().isEmpty());
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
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

    void aNonSongItemKeepsTheLastSongEdited_data() { nonSongItems(); }
    void aNonSongItemKeepsTheLastSongEdited()
    {
        QFETCH(int, index);
        QQuickWindow *window = serviceWindow();
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[0]));
        QVERIFY(toolsShowFor(window, m_songIds[0]));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QVERIFY(pickRow(window, index));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[0]));
    }

    void aNonSongItemWithNothingEditedSaysWhatToDo_data() { nonSongItems(); }
    void aNonSongItemWithNothingEditedSaysWhatToDo()
    {
        QFETCH(int, index);
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, index));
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

    // The service item still names the deleted song: Edit says so instead of a generic prompt.
    void aServiceItemWhoseSongWasDeletedSaysSo()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(pickRow(window, kSong2Item));
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songIds[1]));
        QVERIFY(toolsShowFor(window, m_songIds[1]));
        QVERIFY(session(window)->deleteSong());
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        pickLibrarySong(m_songIds[0]);   // an earlier pick mustn't open in its place
        QVERIFY(pickRow(window, kSong2Item));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(emptyStateShows(window, "That song is no longer in the library. Return to Show or press ⌘F to search."));
    }

    // #175: viewing another service than the one running, its song item opens in Edit.
    void aSongItemInAViewedServiceOpensInEdit()
    {
        QQuickWindow *window = serviceWindow();
        QVERIFY(m_services->goLive(kSong1Item));
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->addSong(m_songIds[1]));
        QVERIFY(pickRow(window, 0));
        QVERIFY(m_live->liveServiceId() != QUuid::fromString(m_services->openId()));
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(toolsShowFor(window, m_songIds[1]));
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

    // With no window: what Cmd+2 and Cmd+3 read from ServiceList after a pick. Edit opens
    // ServiceList.selectedSongId when ServiceList.inGrid, and keeps its song when that's "".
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

    // #175: a song item of a service viewed while another one runs.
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

    // Only operatorPicked replaces the song Edit has open. The service's own moves of the
    // selection onto a song item (opening the live service again, a re-import landing, search
    // adding a song) emit only itemPicked.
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
        m_services->showLibrarySong();   // as search opening a library song in Edit leaves it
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

    // So Edit opens it and says it's gone (tst_songeditor's aSongNoLongerInTheLibrarySaysSo),
    // instead of opening an earlier pick or saying no song is selected.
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

    static void nonSongItems()
    {
        QTest::addColumn<int>("index");
        QTest::newRow("header") << kHeaderItem;
        QTest::newRow("placeholder") << kPlaceholderItem;
        QTest::newRow("media") << kMediaItem;
    }

    // sundayService(), with the window active in Show.
    QQuickWindow *serviceWindow()
    {
        sundayService();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        return window;
    }

    // Song 1, a header, a song placeholder, a media item, Song 2, Song 2 again in Planning
    // Center's own group order; the service open, nothing selected in it or in the library.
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

#include "library/library.h"
#include "library/servicegridmodel.h"
#include "library/servicelist.h"
#include "library/songeditor.h"
#include "library/songlibrary.h"
#include "service/servicestore.h"
#include "live/livestate.h"
#include "song/song.h"
#include "template/overrides.h"

#include <QAbstractItemModelTester>
#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "otherprogram.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The whole service in Show mode (#155): every item's slides under its header, packed into
// rows of tiles, with headers the operator can collapse for the session.
class ServiceGridTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(m_songs && m_live && m_services);
        ++m_libraries;
        QVERIFY(m_songs->openLibrary(libraryFolder()));
    }

    void cleanup() { m_engine.reset(); }

    // Each item's slides, as LiveState steps them, whichever item is selected.
    void slidesForGivesEachItemsSlides()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Amazing Grace", {"Amazing grace", "How sweet the sound"})));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        m_services->select(1);

        QCOMPARE(texts(m_services->slidesFor(0)), (QStringList{"Amazing grace", "How sweet the sound"}));
        QCOMPARE(texts(m_services->slidesFor(1)), QStringList{"Good morning"});
        QCOMPARE(m_services->slidesFor(0).first().toMap().value("groupLabel").toString(), QStringLiteral("Verse 1"));
        QVERIFY(m_services->slidesFor(2).isEmpty());
        QVERIFY(m_services->slidesFor(-1).isEmpty());
    }

    // Show mode lists a song's disabled slides too, each with no live index, so the operator can
    // find one and enable it (#533). The slides after a disabled slide are numbered as if it weren't
    // there, as goto_slide counts them.
    void slidesForListsDisabledSlidesWithoutALiveIndex()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3"}, {1})));

        const QVariantList slides = m_services->slidesFor(0);
        QCOMPARE(texts(slides), (QStringList{"g1", "g2", "g3"}));
        QList<int> liveIndexes;
        for (const QVariant &slide : slides)
            liveIndexes << slide.toMap().value("liveIndex").toInt();
        QCOMPARE(liveIndexes, (QList<int>{0, -1, 1}));
        QVERIFY(!slides[1].toMap().value("slideKey").toString().isEmpty());   // the slide menu edits it
        // The live item still has only the enabled slides.
        QVERIFY(m_services->goLive(0, 1));
        QCOMPARE(m_live->slideCount(), 2);
    }

    // Enabling or disabling a slide before the live one keeps that slide on air, at its new live
    // index, and the grid's live mark follows it to the same tile (#533).
    void enablingASlideBeforeTheLiveOneKeepsItsTile()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString songId = makeSong("Grace", {"g1", "g2", "g3"}, {1});
        QVERIFY(m_services->addSong(songId));
        ServiceGridModel grid;
        grid.setColumns(2);
        grid.setServices(m_services);
        QVERIFY(m_services->goLive(0, 1));   // g3
        const QString onAir = m_live->slideKey();
        const auto setG2Enabled = [&](bool enabled) {
            Song song = *m_songs->loadSong(QUuid::fromString(songId));
            overrides::setSlideEnabled(song.groups[0].slideOverrides[1], enabled);
            return m_songs->saveSong(song).ok;
        };

        QVERIFY(setG2Enabled(true));
        QTRY_COMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->slideKey(), onAir);
        QTRY_COMPARE(m_services->slidesFor(0).value(2).toMap().value("liveIndex").toInt(), 2);
        QCOMPARE(grid.rowOf(0, m_live->slideIndex()), grid.rowOfTile(0, 2));

        QVERIFY(setG2Enabled(false));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->slideKey(), onAir);
        QTRY_COMPARE(m_services->slidesFor(0).value(2).toMap().value("liveIndex").toInt(), 1);
        QCOMPARE(grid.rowOf(0, m_live->slideIndex()), grid.rowOfTile(0, 2));
    }

    // The Edit menu's keys use this to find the picked slide's tile, on screen or not (#558).
    void findSlideGivesTheFirstTileThatShowsASlide()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Other", {"o1"})));
        const QString songId = makeSong("Grace", {"g1", "g2", "g3"}, {2});
        QVERIFY(m_services->addSong(songId));
        QVERIFY(m_services->addSong(songId));
        ServiceGridModel grid;
        grid.setColumns(2);
        grid.setServices(m_services);
        const QVariantMap g3 = m_services->slidesFor(1).value(2).toMap();   // disabled
        const QString key = g3.value("slideKey").toString();
        const QVariantMap found = grid.findSlide(songId, key);
        QCOMPARE(found.value("itemIndex").toInt(), 1);
        QCOMPARE(found.value("slide").toMap().value("text").toString(), QStringLiteral("g3"));
        QCOMPARE(found.value("row").toInt(), grid.rowOfTile(1, 2));

        // A collapsed item shows no tiles, so the first tile belongs to the next item.
        m_services->setCollapsed(m_services->items().value(1).toMap().value("id").toString(), true);
        QCOMPARE(grid.findSlide(songId, key).value("itemIndex").toInt(), 2);
        QVERIFY(grid.findSlide(songId, "none/0").isEmpty());
        QVERIFY(grid.findSlide("", "").isEmpty());   // slides that aren't song slides have no ids
    }

    void collapsingAnItemListsIt()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        QVERIFY(m_services->addText(m_services->openId(), "Offering", "Give"));
        const QString welcome = itemId(0);
        QSignalSpy changed(m_services, &ServiceList::collapsedChanged);

        m_services->setCollapsed(welcome, true);
        QCOMPARE(m_services->collapsed(), QStringList{welcome});
        QCOMPARE(changed.size(), 1);

        m_services->setCollapsed(welcome, true);   // already collapsed
        QCOMPARE(changed.size(), 1);

        m_services->setCollapsed(welcome, false);
        QVERIFY(m_services->collapsed().isEmpty());
        QCOMPARE(changed.size(), 2);
    }

    // An id the open service doesn't have (gone, or another service's) changes nothing.
    void collapsingAnItemNotInTheServiceDoesNothing()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        QSignalSpy changed(m_services, &ServiceList::collapsedChanged);

        m_services->setCollapsed(QUuid::createUuid().toString(QUuid::WithoutBraces), true);
        m_services->setCollapsed("not-an-id", true);
        QVERIFY(m_services->collapsed().isEmpty());
        QCOMPARE(changed.size(), 0);
    }

    // The list is the open service's: opening another shows that one's, and coming back
    // finds the first as it was left, for the rest of the session.
    void eachServiceKeepsItsOwnCollapsedItems()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        const QString welcome = itemId(0);
        m_services->setCollapsed(welcome, true);
        QSignalSpy changed(m_services, &ServiceList::collapsedChanged);

        QVERIFY(m_services->createService("Wednesday"));
        QVERIFY(m_services->collapsed().isEmpty());
        QCOMPARE(changed.size(), 1);

        QVERIFY(m_services->openService(sunday));
        QCOMPARE(m_services->collapsed(), QStringList{welcome});
        QCOMPARE(changed.size(), 2);
    }

    void aMovedItemStaysCollapsed()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        QVERIFY(m_services->addText(m_services->openId(), "Offering", "Give"));
        const QString welcome = itemId(0);
        m_services->setCollapsed(welcome, true);

        QVERIFY(m_services->moveItem(0, 1));
        QCOMPARE(itemId(1), welcome);
        QCOMPARE(m_services->collapsed(), QStringList{welcome});
    }

    // An item added into a folded section unfolds the section, so the operator sees the item (#304).
    // Every add unfolds the section, whatever the item's kind and however it was placed.
    void anItemAddedIntoAFoldedSectionUnfoldsIt_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<int>("selected");
        QTest::addColumn<int>("at");
        QTest::addColumn<int>("landsAt");
        QTest::addColumn<bool>("unfolds");

        // Welcome, Worship (folded header), Grace, Hymn, Sending (header)
        const QStringList kinds = {"song", "text", "blank", "media", "scripture"};
        for (const QString &kind : kinds) {
            const QByteArray k = kind.toUtf8();
            QTest::newRow(k + " after the folded header") << kind << 1 << -1 << 2 << true;
            QTest::newRow(k + " after a folded item") << kind << 3 << -1 << 4 << true;
            if (kind != "text" && kind != "blank")   // dropped where the line shows
                QTest::newRow(k + " before the next header") << kind << 0 << 4 << 4 << true;
            QTest::newRow(k + " above the section") << kind << 0 << -1 << 1 << false;
            QTest::newRow(k + " in the next section") << kind << 4 << -1 << 5 << false;
            QTest::newRow(k + " with nothing selected") << kind << -1 << -1 << 5 << false;   // at the end
        }
    }

    void anItemAddedIntoAFoldedSectionUnfoldsIt()
    {
        QFETCH(QString, kind);
        QFETCH(int, selected);
        QFETCH(int, at);
        QFETCH(int, landsAt);
        QFETCH(bool, unfolds);
        const QString worship = makeFoldedService();
        const QString service = m_services->openId();
        m_services->select(selected);
        QCOMPARE(m_services->selectedIndex(), selected);

        // Text and blank slides always go after the selection. The other kinds go at `at`, as a
        // drop does.
        bool added = false;
        if (kind == "song")
            added = m_services->addSong(makeSong("Amazing Grace", {"Amazing grace"}), at);
        else if (kind == "text")
            added = m_services->addText(service, "Notices", "Welcome, everyone");
        else if (kind == "blank")
            added = m_services->addText(service, "Blank", "");
        else if (kind == "media")
            added = m_services->addMedia(service, QUuid::createUuid().toString(QUuid::WithoutBraces), "Countdown", at);
        else if (kind == "scripture")
            added = m_services->addScripture(service, "John 3:16", at);
        QVERIFY(added);

        QCOMPARE(m_services->items().size(), 6);
        QCOMPARE(m_services->selectedIndex(), landsAt);
        QCOMPARE(m_services->collapsed(), unfolds ? QStringList() : QStringList{worship});
    }

    // An item moved into a folded section also unfolds the section. This holds for a drag and for
    // Alt+Up past the next section's header. A move within another section leaves the folded one
    // folded.
    void anItemMovedIntoAFoldedSectionUnfoldsIt()
    {
        const QString worship = makeFoldedService();
        const QString service = m_services->openId();
        m_services->select(4);
        QVERIFY(m_services->addText(service, "Blessing", "Go in peace"));   // 5
        QVERIFY(m_services->addText(service, "Amen", "Amen"));   // 6

        QVERIFY(m_services->moveItem(6, 5));   // Amen above Blessing, under Sending
        QCOMPARE(m_services->collapsed(), QStringList{worship});

        QVERIFY(m_services->moveItem(5, 4));   // Amen above Sending: the end of Worship's section
        QCOMPARE(m_services->items().value(4).toMap().value("title").toString(), QStringLiteral("Amen"));
        QVERIFY(m_services->collapsed().isEmpty());

        m_services->setCollapsed(worship, true);
        QVERIFY(m_services->moveItem(0, 2));   // Welcome dragged down onto Grace
        QCOMPARE(m_services->items().value(2).toMap().value("title").toString(), QStringLiteral("Welcome"));
        QVERIFY(m_services->collapsed().isEmpty());
    }

    // A new header starts its own section and always shows, so the folded section stays folded.
    void aHeaderAddedAfterAFoldedHeaderLeavesItFolded()
    {
        const QString worship = makeFoldedService();
        m_services->select(1);

        QVERIFY(m_services->addHeader(m_services->openId(), "Prayer"));
        QCOMPARE(m_services->selectedIndex(), 2);
        QCOMPARE(m_services->collapsed(), QStringList{worship});
    }

    // A failed add changes nothing, so a folded section stays folded.
    void aFailedAddLeavesItsSectionFolded()
    {
        const QString worship = makeFoldedService();
        const QString grace = makeSong("Amazing Grace", {"Amazing grace"});
        m_services->select(3);
        QVERIFY(!m_services->addSong(QUuid::createUuid().toString(QUuid::WithoutBraces)));   // no such song
        QCOMPARE(m_services->collapsed(), QStringList{worship});

        OtherProgram other(libraryFolder());
        QVERIFY(other.holdWriteLock());
        QVERIFY(!m_services->addSong(grace, -1));   // as a song dropped on the Services tab
        QVERIFY2(m_services->report().contains("in use"), qPrintable(m_services->report()));
        QCOMPARE(m_services->collapsed(), QStringList{worship});
        QVERIFY(!m_services->addText(m_services->openId(), "Notices", "Welcome, everyone"));
        QVERIFY2(m_services->report().contains("in use"), qPrintable(m_services->report()));
        QCOMPARE(m_services->items().size(), 5);
        QCOMPARE(m_services->collapsed(), QStringList{worship});
        QVERIFY(other.releaseLock());
    }

    // Collapsing is never saved: it works while another program holds the library, and the
    // next session starts with everything open.
    void collapsingIsNeverSaved()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        const QString welcome = itemId(0);
        {
            OtherProgram other(libraryFolder());
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            m_services->setCollapsed(welcome, true);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(m_services->collapsed(), QStringList{welcome});
            QVERIFY(m_services->report().isEmpty());
            QVERIFY(other.releaseLock());
        }

        m_engine.reset();   // quit
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(m_songs->openLibrary(libraryFolder()));
        QCOMPARE(m_services->openId(), sunday);
        QCOMPARE(itemId(0), welcome);
        QVERIFY(m_services->collapsed().isEmpty());
    }

    // A header row per item, then its slides in rows of `columns` tiles; an item with no
    // slides is just its header.
    void rowsPackEachItemsSlidesUnderItsHeader()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3", "g4", "g5"})));
        QVERIFY(m_services->addText(service, "Welcome", "Good morning"));
        QVERIFY(m_services->addHeader(service, "Sermon"));
        ServiceGridModel grid;
        QAbstractItemModelTester tester(&grid);
        grid.setColumns(2);
        grid.setServices(m_services);

        QCOMPARE(layout(grid), (QStringList{"# Grace (5)", "0: g1|g2", "2: g3|g4", "4: g5",
                                            "# Welcome (1)", "0: Good morning", "# Sermon (0)"}));
        QCOMPARE(value(grid, 1, "itemIndex").toInt(), 0);
        QCOMPARE(value(grid, 5, "itemIndex").toInt(), 1);
        QCOMPARE(value(grid, 6, "item").toMap().value("kind").toString(), QStringLiteral("header"));
        QCOMPARE(lastRows(grid), (QList<int>{3, 5}));

        grid.setColumns(3);
        QCOMPARE(lastRows(grid), (QList<int>{2, 4}));
        QCOMPARE(layout(grid), (QStringList{"# Grace (5)", "0: g1|g2|g3", "3: g4|g5",
                                            "# Welcome (1)", "0: Good morning", "# Sermon (0)"}));
    }

    // Collapsing takes the item's slide rows out and expanding puts them back, without
    // resetting the model, so the view keeps its place.
    void collapsingAHeaderHidesItsSlides()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3"})));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        ServiceGridModel grid;
        QAbstractItemModelTester tester(&grid);
        grid.setColumns(2);
        grid.setServices(m_services);
        QSignalSpy reset(&grid, &QAbstractItemModel::modelAboutToBeReset);
        QSignalSpy removed(&grid, &QAbstractItemModel::rowsRemoved);
        QSignalSpy inserted(&grid, &QAbstractItemModel::rowsInserted);

        m_services->setCollapsed(itemId(0), true);
        QCOMPARE(layout(grid), (QStringList{"# Grace (3)", "# Welcome (1)", "0: Good morning"}));
        QVERIFY(value(grid, 0, "collapsed").toBool());
        QVERIFY(!value(grid, 1, "collapsed").toBool());
        QCOMPARE(removed.size(), 1);
        QCOMPARE(removed[0][1].toInt(), 1);
        QCOMPARE(removed[0][2].toInt(), 2);

        m_services->setCollapsed(itemId(0), false);
        QCOMPARE(layout(grid), (QStringList{"# Grace (3)", "0: g1|g2", "2: g3", "# Welcome (1)", "0: Good morning"}));
        QVERIFY(!value(grid, 0, "collapsed").toBool());
        QCOMPARE(inserted.size(), 1);
        QCOMPARE(inserted[0][1].toInt(), 1);
        QCOMPARE(inserted[0][2].toInt(), 2);
        QCOMPARE(reset.size(), 0);
    }

    // Where a slide is, for following the live one: its row, or its header's when collapsed.
    void rowOfFindsTheRowShowingASlide()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3", "g4", "g5"})));
        QVERIFY(m_services->addText(service, "Welcome", "Good morning"));
        QVERIFY(m_services->addHeader(service, "Sermon"));
        ServiceGridModel grid;
        grid.setColumns(2);
        grid.setServices(m_services);

        QCOMPARE(grid.rowOf(0, -1), 0);
        QCOMPARE(grid.rowOf(0, 0), 1);
        QCOMPARE(grid.rowOf(0, 1), 1);
        QCOMPARE(grid.rowOf(0, 3), 2);
        QCOMPARE(grid.rowOf(0, 4), 3);
        QCOMPARE(grid.rowOf(1, 0), 5);
        QCOMPARE(grid.rowOf(2, -1), 6);
        QCOMPARE(grid.rowOf(2, 0), -1);   // a header item has no slides
        QCOMPARE(grid.rowOf(0, 5), -1);
        QCOMPARE(grid.rowOf(3, 0), -1);
        QCOMPARE(grid.rowOf(-1, 0), -1);

        m_services->setCollapsed(itemId(0), true);
        QCOMPARE(grid.rowOf(0, 3), 0);
        QCOMPARE(grid.rowOf(1, 0), 2);
    }

    // rowOf takes a live index, like LiveState's slideIndex, and finds that slide's tile, skipping the
    // disabled slides the grid lists (#533). The first row belongs to the first tile, disabled or not.
    void rowOfCountsLiveSlidesPastDisabledOnes()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3", "g4", "g5"}, {0, 1})));
        ServiceGridModel grid;
        grid.setColumns(2);
        grid.setServices(m_services);

        QCOMPARE(grid.rowOf(0, -1), 0);
        QCOMPARE(grid.rowOf(0, 0), 2);   // g3
        QCOMPARE(grid.rowOf(0, 2), 3);   // g5
        QCOMPARE(grid.rowOf(0, 3), -1);
        QCOMPARE(grid.rowOfTile(0, 1), 1);   // g2, disabled
        QCOMPARE(grid.rowOfTile(0, -2), -1);
        QCOMPARE(grid.firstRowOf(0), 1);
        // The header counts the slides that can go live, as the tiles are numbered, and every tile.
        QCOMPARE(value(grid, 0, "liveSlideCount").toInt(), 3);
        QCOMPARE(value(grid, 0, "slideCount").toInt(), 5);
    }

    // A pick scrolls to the item's first slide, or to its header when the item has no slides or
    // is collapsed (#512).
    void firstRowOfIsAnItemsFirstSlideOrItsHeader()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3", "g4", "g5"})));
        QVERIFY(m_services->addText(service, "Welcome", "Good morning"));
        QVERIFY(m_services->addHeader(service, "Sermon"));
        ServiceGridModel grid;
        grid.setColumns(2);
        grid.setServices(m_services);

        QCOMPARE(grid.firstRowOf(0), 1);
        QCOMPARE(grid.firstRowOf(1), 5);
        QCOMPARE(grid.firstRowOf(2), 6);   // a header: its header row
        QCOMPARE(grid.firstRowOf(3), -1);
        QCOMPARE(grid.firstRowOf(-1), -1);

        m_services->setCollapsed(itemId(0), true);
        QCOMPARE(grid.firstRowOf(0), 0);
        QCOMPARE(grid.firstRowOf(1), 2);
    }

    // Moving an item moves its rows, collapsed or not, and the indexes follow.
    void rowsFollowAMove()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3"})));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        ServiceGridModel grid;
        QAbstractItemModelTester tester(&grid);
        grid.setColumns(2);
        grid.setServices(m_services);
        m_services->setCollapsed(itemId(1), true);
        QSignalSpy reset(&grid, &QAbstractItemModel::modelAboutToBeReset);

        QVERIFY(m_services->moveItem(1, 0));
        QCOMPARE(layout(grid), (QStringList{"# Welcome (1)", "# Grace (3)", "0: g1|g2", "2: g3"}));
        QCOMPARE(value(grid, 0, "itemIndex").toInt(), 0);
        QCOMPARE(value(grid, 3, "itemIndex").toInt(), 1);
        QCOMPARE(grid.rowOf(1, 2), 3);
        QCOMPARE(reset.size(), 0);
    }

    // Removing a collapsed item only takes its header out, and the rows on their way out
    // still say what they were while the view lets them go.
    void removingACollapsedItemOnlyRemovesItsRows()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3"})));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        ServiceGridModel grid;
        QAbstractItemModelTester tester(&grid);
        grid.setColumns(2);
        grid.setServices(m_services);
        m_services->setCollapsed(itemId(0), true);
        const RowRecorder recorder(grid);

        QVERIFY(m_services->removeItem(m_services->openId(), itemId(0)));
        QCOMPARE(layout(grid), (QStringList{"# Welcome (1)", "0: Good morning"}));
        QCOMPARE(recorder.removed, QStringList{"Grace"});
        QCOMPARE(recorder.inserted, QStringList{});
    }

    // Opening another service takes the old one's rows out as they were (collapsed items
    // stay collapsed) and puts the new one's in.
    void openingAnotherServiceSwapsItsRows()
    {
        QVERIFY(m_services->createService("Wednesday"));
        const QString wednesday = m_services->openId();
        QVERIFY(m_services->addText(wednesday, "Offering", "Give"));
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Grace", {"g1", "g2", "g3"})));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        ServiceGridModel grid;
        QAbstractItemModelTester tester(&grid);
        grid.setColumns(2);
        grid.setServices(m_services);
        m_services->setCollapsed(itemId(0), true);
        const RowRecorder recorder(grid);

        QVERIFY(m_services->openService(wednesday));
        QCOMPARE(layout(grid), (QStringList{"# Offering (1)", "0: Give"}));
        QCOMPARE(recorder.removed, (QStringList{"Grace", "Welcome", "Welcome"}));
        QCOMPARE(recorder.inserted, (QStringList{"Offering", "Offering"}));
    }

    // A song edited in the library shows in its rows.
    void rowsShowAnEditedSong()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString grace = makeSong("Grace", {"g1", "g2", "g3"});
        QVERIFY(m_services->addSong(grace));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        ServiceGridModel grid;
        QAbstractItemModelTester tester(&grid);
        grid.setColumns(2);
        grid.setServices(m_services);
        QSignalSpy changed(&grid, &QAbstractItemModel::dataChanged);

        Song song = *m_songs->loadSong(QUuid::fromString(grace));
        song.groups[0].slides = QStringList{"G1", "g2", "g3", "g4", "g5"};
        QVERIFY(m_songs->saveSong(song).ok);
        QCOMPARE(layout(grid), (QStringList{"# Grace (5)", "0: G1|g2", "2: g3|g4", "4: g5", "# Welcome (1)", "0: Good morning"}));
        QVERIFY(!changed.isEmpty());
    }

    // A text slide's tile draws only a background set on the slide itself or on its service item
    // (#513). The tile doesn't draw backgrounds the slide inherits from its group, its song or the
    // service default, though the outputs still show them. A song slide carries its song's id and
    // its slide key from the song editor.
    void aTextTileDrawsOnlyABackgroundSetOnItsSlideOrItem()
    {
        const QString songBg = newId(), groupBg = newId(), serviceBg = newId(), own = newId(), itemBg = newId();
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        const QString grace = makeSong("Grace", {"g1", "g2"});
        QVERIFY(m_services->addSong(grace));
        QVERIFY(m_services->addText(service, "Welcome", "Welcome"));
        QVERIFY(m_services->setServiceBackground(service, serviceBg));
        Song song = *m_songs->loadSong(QUuid::fromString(grace));
        song.defaultBackground = BackgroundRef::media(QUuid::fromString(songBg));
        song.groups[0].defaultBackground = BackgroundRef::media(QUuid::fromString(groupBg));
        QVERIFY(m_songs->saveSong(song).ok);
        QCOMPARE(tileBackgrounds(0), (QStringList{"", ""}));
        QCOMPARE(tileBackgrounds(1), QStringList{""});
        QCOMPARE(slide(0, 0).value("songId").toString(), grace);
        QCOMPARE(slide(0, 0).value("slideKey").toString(), slideKey(song.groups[0].id, 0));

        song.groups[0].fitSlideOverrides();
        overrides::setBackground(song.groups[0].slideOverrides[0], BackgroundRef::media(QUuid::fromString(own)));
        QVERIFY(m_songs->saveSong(song).ok);
        QCOMPARE(tileBackgrounds(0), (QStringList{own, ""}));

        // An item's background shows on all its tiles, and wins over the slide's on the outputs.
        QVERIFY(m_services->setItemBackground(service, itemId(0), itemBg));
        QCOMPARE(tileBackgrounds(0), (QStringList{itemBg, itemBg}));
        QVERIFY(m_services->setItemBackground(service, itemId(1), itemBg));
        QCOMPARE(tileBackgrounds(1), QStringList{itemBg});
        QVERIFY(m_services->setItemBackground(service, itemId(1), QString()));
        QCOMPARE(tileBackgrounds(1), QStringList{""});

        // A media item's tile draws its media. Slides of text items and media items have no song.
        QVERIFY(m_services->addMedia(service, own, "Own", -1));
        QCOMPARE(tileBackgrounds(2), QStringList{own});
        for (int item : {1, 2}) {
            QCOMPARE(slide(item, 0).value("songId").toString(), QString());
            QCOMPARE(slide(item, 0).value("slideKey").toString(), QString());
        }
    }

    // Only a slide the stored song has can take a background (#513) or open the slide menu (#514).
    // An Intro step that a Planning Center sequence adds has no key and no group. So does the blank
    // slide shown for a group with no slides. The menu's Group item marks the slide's group.
    void aSlideTheStoredSongLacksHasNoKey()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        const QString grace = makeSong("Grace", {"g1"});
        Song song = *m_songs->loadSong(QUuid::fromString(grace));
        song.groups << Group{QUuid::createUuid(), "Chorus", "", {}};
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_services->addSong(grace));
        ServiceStore store(*m_songs->library());
        std::optional<Service> stored = store.load(QUuid::fromString(service));
        QVERIFY(stored);
        stored->items[0].customSequence = {"Intro", "Verse 1", "Chorus"};
        QVERIFY(store.save(*stored).ok);
        QVERIFY(m_services->openService(service));

        QCOMPARE(m_services->slidesFor(0).size(), 3);
        QCOMPARE(slide(0, 0).value("slideKey").toString(), QString());
        QCOMPARE(slide(0, 0).value("songId").toString(), QString());
        QCOMPARE(slide(0, 1).value("slideKey").toString(), slideKey(song.groups[0].id, 0));
        QCOMPARE(slide(0, 1).value("groupId").toString(), song.groups[0].id.toString(QUuid::WithoutBraces));
        QCOMPARE(slide(0, 2).value("slideKey").toString(), QString());
        QCOMPARE(slide(0, 2).value("groupId").toString(), QString());
    }

    // When the song editor sets a slide background, from a drop on the tile or from Edit, it saves
    // only the slide overrides. The tile still draws that background (#513).
    void aBackgroundTheEditorSetsShowsOnTheTile()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString grace = makeSong("Grace", {"g1", "g2"});
        QVERIFY(m_services->addSong(grace));
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        std::unique_ptr<SongEditor> editor(qobject_cast<SongEditor *>(component.create()));
        QVERIFY2(editor, qPrintable(component.errorString()));

        const QString own = newId();
        QVERIFY(editor->selectSlidesOf(grace, {slide(0, 1).value("slideKey").toString()}));
        editor->setSlideBackground(own);
        QTRY_COMPARE(tileBackgrounds(0), (QStringList{"", own}));
    }

    // Saving a song's slide overrides rebuilds the open service only when it uses that song. The
    // running service then uses the edit at the next go-live, as after any other song edit.
    void aStyleSaveRebuildsOnlyAServiceWithTheSong()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString grace = makeSong("Grace", {"g1"});
        const QString other = makeSong("Other", {"o1"});
        QVERIFY(m_services->addSong(makeSong("Opening", {"x1"})));
        QVERIFY(m_services->addSong(grace));
        QVERIFY(m_services->goLive(0));
        QSignalSpy changed(m_services, &ServiceList::serviceChanged);
        const auto saveStyle = [this](const QString &id) {
            Song song = *m_songs->loadSong(QUuid::fromString(id));
            song.groups[0].fitSlideOverrides();
            overrides::setSlideNotes(song.groups[0].slideOverrides[0], QStringLiteral("Softly"));
            return m_songs->saveSlideOverrides(song).ok;
        };
        QVERIFY(saveStyle(other));
        QCOMPARE(changed.count(), 0);
        QVERIFY(saveStyle(grace));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_live->serviceItems().value(1).slides.value(0).notes, QStringLiteral("Softly"));
    }

    // A long service: 50 songs of 10 slides. The time is logged to watch; the bound only
    // catches something gone badly wrong, as CI machines are slow.
    void buildingFiveHundredSlidesIsQuick()
    {
        QVERIFY(m_services->createService("Conference"));
        for (int song = 0; song < 50; ++song) {
            QStringList slides;
            for (int slide = 0; slide < 10; ++slide)
                slides << QStringLiteral("Song %1 line %2").arg(song).arg(slide);
            QVERIFY(m_services->addSong(makeSong(QStringLiteral("Song %1").arg(song), slides)));
        }
        ServiceGridModel grid;
        grid.setColumns(4);

        QElapsedTimer t;
        t.start();
        grid.setServices(m_services);
        const qint64 build = t.elapsed();
        t.restart();
        m_services->setCollapsed(itemId(0), true);
        const qint64 collapse = t.elapsed();
        qInfo("500 slides: built %d rows in %lld ms; collapsing the first item took %lld ms",
              grid.rowCount(), build, collapse);

        QCOMPARE(grid.rowCount(), 50 + 49 * 3);
        QVERIFY2(build < 1000, qPrintable(QString::number(build)));
        QVERIFY2(collapse < 1000, qPrintable(QString::number(collapse)));
    }

    // How Show mode makes it (#156): in QML, over the ServiceList singleton.
    void qmlMakesOneOverTheServiceList()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nServiceGridModel { services: ServiceList; columns: 3 }", QUrl());
        std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *grid = qobject_cast<ServiceGridModel *>(object.get());
        QVERIFY(grid);
        QCOMPARE(grid->services(), m_services);
        QCOMPARE(grid->columns(), 3);
        QCOMPARE(layout(*grid), (QStringList{"# Welcome (1)", "0: Good morning"}));
    }

private:
    QString libraryFolder() const { return m_dir.filePath(QString::number(m_libraries)); }
    QString itemId(int index) const { return m_services->items().value(index).toMap().value("id").toString(); }

    // Opens Welcome, Worship (header), Grace, Hymn, Sending (header) with Worship folded, and
    // returns Worship's id.
    QString makeFoldedService()
    {
        if (!m_services->createService("Sunday"))
            qFatal("couldn't create the service");
        const QString service = m_services->openId();
        m_services->addText(service, "Welcome", "Good morning");
        m_services->addHeader(service, "Worship");
        m_services->addText(service, "Grace", "Amazing grace");
        m_services->addText(service, "Hymn", "Holy, holy, holy");
        m_services->addHeader(service, "Sending");
        const QString worship = itemId(1);
        m_services->setCollapsed(worship, true);
        return worship;
    }

    // A song with one group, "Verse 1", holding `slides`; returns its id.
    static QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
    QVariantMap slide(int item, int index) const { return m_services->slidesFor(item).value(index).toMap(); }
    // Returns the background asset that each tile of item `item` draws, or "" for none.
    QStringList tileBackgrounds(int item) const
    {
        QStringList out;
        for (const QVariant &s : m_services->slidesFor(item))
            out << s.toMap().value("background").toMap().value("id").toString();
        return out;
    }

    // `disabled` holds the indexes of the slides it stores as disabled.
    QString makeSong(const QString &title, const QStringList &slides, const QList<int> &disabled = {})
    {
        Song song;
        song.title = title;
        song.groups = {Group{QUuid::createUuid(), "Verse 1", "", slides}};
        song.groups[0].fitSlideOverrides();
        for (int i : disabled)
            overrides::setSlideEnabled(song.groups[0].slideOverrides[i], false);
        const SongStore::Result saved = m_songs->saveSong(song);
        if (!saved.ok)
            qWarning() << "couldn't save" << title << saved.error;
        return song.id.toString(QUuid::WithoutBraces);
    }

    // The item title of each row the grid takes out (as it goes) and puts in.
    struct RowRecorder {
        explicit RowRecorder(ServiceGridModel &grid)
        {
            const auto titles = [&grid](int first, int last, QStringList &out) {
                for (int row = first; row <= last; ++row)
                    out << value(grid, row, "item").toMap().value("title").toString();
            };
            QObject::connect(&grid, &QAbstractItemModel::rowsAboutToBeRemoved, &grid,
                             [this, titles](const QModelIndex &, int first, int last) { titles(first, last, removed); });
            QObject::connect(&grid, &QAbstractItemModel::rowsInserted, &grid,
                             [this, titles](const QModelIndex &, int first, int last) { titles(first, last, inserted); });
        }
        QStringList removed;
        QStringList inserted;
    };

    static QVariant value(const ServiceGridModel &grid, int row, const QByteArray &role)
    {
        return grid.data(grid.index(row), grid.roleNames().key(role, -1));
    }

    // The rows that contain the end of an item's slides.
    static QList<int> lastRows(const ServiceGridModel &grid)
    {
        QList<int> out;
        for (int row = 0; row < grid.rowCount(); ++row) {
            if (value(grid, row, "lastRow").toBool())
                out << row;
        }
        return out;
    }

    // One line per row: "# Title (slides)" for a header, "first: text|text" for tiles.
    static QStringList layout(const ServiceGridModel &grid)
    {
        QStringList out;
        for (int row = 0; row < grid.rowCount(); ++row) {
            if (value(grid, row, "rowType").toString() == "header") {
                out << QStringLiteral("# %1 (%2)")
                           .arg(value(grid, row, "item").toMap().value("title").toString())
                           .arg(value(grid, row, "slideCount").toInt());
            } else {
                out << QStringLiteral("%1: %2")
                           .arg(value(grid, row, "firstSlide").toInt())
                           .arg(texts(value(grid, row, "slides").toList()).join('|'));
            }
        }
        return out;
    }

    static QStringList texts(const QVariantList &slides)
    {
        QStringList out;
        for (const QVariant &s : slides)
            out << s.toMap().value("text").toString();
        return out;
    }

    QTemporaryDir m_dir;
    int m_libraries = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    LiveState *m_live = nullptr;
    ServiceList *m_services = nullptr;
};

QTEST_MAIN(ServiceGridTest)
#include "tst_servicegrid.moc"

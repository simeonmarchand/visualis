#include "live/itemtiming.h"
#include "pco/itemmedia.h"
#include "pco/planimport.h"
#include "pco/reimport.h"

#include "reimportplans.h"
#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "template/overrides.h"
#include "template/template.h"

#include <QJsonArray>
#include <QtTest>

using namespace visualis;
using namespace visualis::testing;

namespace {

// The merge's line about `field`, if it has one.
std::optional<ReimportChange> changeFor(const ReimportResult &r, const QString &field)
{
    for (const ReimportChange &c : r.changes)
        if (c.field == field)
            return c;
    return std::nullopt;
}

} // namespace

// The merge's rules, one case each (#56). tst_reimportproperties checks them all at once on
// generated runs.
class ReimportTest : public QObject
{
    Q_OBJECT

private slots:
    void theSamePlanIsUpToDate()
    {
        const QList<PcoItem> plan{plain("1", "Worship", PcoItemType::Header), song("2", "Amazing Grace")};
        const Service mine = local(plan);
        const ReimportResult r = mergeReimport(mine, import(plan));
        QVERIFY(r.upToDate());
        QCOMPARE(r.summary(), QStringLiteral("Up to date with Planning Center."));
        QCOMPARE(r.service.items, mine.items);
    }

    void planningCentersChangesApply()
    {
        const Service mine = local({song("1", "Amazing Grace"), plain("2", "Welcome")});
        PcoItem retitled = song("1", "Amazing Grace (My Chains Are Gone)", {"Verse 1", "Verse 2"});
        const ReimportResult r = mergeReimport(mine, import({retitled, plain("2", "Welcome")}));
        QCOMPARE(r.service.items[0].title, retitled.title);
        QCOMPARE(r.service.items[0].customSequence, (QStringList{"Verse 1", "Verse 2"}));
        QCOMPARE(r.service.items[0].id, mine.items[0].id);
        QCOMPARE(kinds(r), (QList<CK>{CK::Changed, CK::Changed}));
        QCOMPARE(r.changes[0].detail, QStringLiteral("Amazing Grace → Amazing Grace (My Chains Are Gone)"));
        QCOMPARE(r.summary(), QStringLiteral("2 changed."));
    }

    void theOperatorsEditIsKept()
    {
        Service mine = local({song("1", "Amazing Grace")});
        mine.items[0].title = "Amazing Grace (choir)";
        const ReimportResult r = mergeReimport(mine, import({song("1", "Amazing Grace!")}));
        QCOMPARE(r.service.items[0].title, QStringLiteral("Amazing Grace (choir)"));
        QCOMPARE(kinds(r), QList<CK>{CK::KeptEdit});
        QCOMPARE(r.changes[0].detail, QStringLiteral("kept “Amazing Grace (choir)”; Planning Center has “Amazing Grace!”"));
        QCOMPARE(r.summary(), QStringLiteral("Kept 1 of your edits."));
    }

    // The Arrangements bar in Show edits the order on the item, including its blank steps (#596).
    void anEditedOrderIsKept()
    {
        const PcoItem planned = song("1", "Amazing Grace", {"Intro", "Verse 1", "Chorus"});
        Service mine = local({planned});
        const QStringList edited{"Intro", "Verse 1", "Chorus", "Bridge"};
        mine.items[0].customSequence = edited;
        const ReimportResult same = mergeReimport(mine, import({planned}));
        QCOMPARE(same.service.items[0].customSequence, edited);

        const ReimportResult r = mergeReimport(mine, import({song("1", "Amazing Grace", {"Intro", "Chorus"})}));
        QCOMPARE(r.service.items[0].customSequence, edited);
        QCOMPARE(kinds(r), QList<CK>{CK::KeptEdit});
        QVERIFY2(r.changes[0].detail.contains("kept “Intro, Verse 1, Chorus, Bridge”; Planning Center has “Intro, Chorus”"),
                 qPrintable(r.changes[0].detail));
    }

    void localWorkIsNeverTouched()
    {
        Service mine = local({song("1", "Amazing Grace"), plain("2", "Welcome")});
        mine.items[0].kind = Kind::Song;
        mine.items[0].ref = QUuid::createUuid();
        mine.items[0].overrides = QJsonObject{{"background", "blue-motion"}, {"slides", QJsonArray{"split"}}};
        mine.items[1].kind = Kind::Text;   // left as a blank slide
        const ReimportResult r = mergeReimport(mine, import({song("1", "Amazing Grace", {"Chorus"}), plain("2", "Welcome!")}));
        QCOMPARE(r.service.items[0].kind, Kind::Song);
        QCOMPARE(r.service.items[0].ref, mine.items[0].ref);
        QCOMPARE(r.service.items[0].overrides, mine.items[0].overrides);
        QCOMPARE(r.service.items[0].customSequence, QStringList{"Chorus"});
        QCOMPARE(r.service.items[1].kind, Kind::Text);
        QCOMPARE(r.service.items[1].title, QStringLiteral("Welcome!"));
    }

    // #622: the file the operator gave an item stays, and Planning Center's other changes still come in.
    void aFileGivenToAnItemIsKept()
    {
        Service mine = local({plain("1", "Countdown", PcoItemType::Media), plain("2", "Welcome"), plain("3", "Offering")});
        QList<QUuid> files;
        for (ServiceItem &item : mine.items) {
            files << QUuid::createUuid();
            setItemMedia(item, files.last());
        }
        const ReimportResult r = mergeReimport(
            mine, import({plain("1", "Countdown", PcoItemType::Media), plain("2", "Welcome!"),
                          plain("3", "Offering", PcoItemType::Media)}));   // now a media item in the plan too
        for (qsizetype i = 0; i < files.size(); ++i) {
            QCOMPARE(r.service.items[i].kind, Kind::Media);
            QCOMPARE(r.service.items[i].ref, files[i]);
        }
        QCOMPARE(r.service.items[1].title, QStringLiteral("Welcome!"));
        QCOMPARE(kinds(r), QList<CK>{CK::Changed});   // the title; nothing to say about the files

        // Clearing the file then gives what the plan has now.
        ServiceItem offering = r.service.items[2];
        clearItemMedia(offering);
        QCOMPARE(offering.kind, Kind::Media);
        QVERIFY(offering.ref.isNull());
    }

    // #99: backgrounds are the operator's: an item's override and the service's default stay
    // through a re-import that changes the item.
    void backgroundsSurviveAReimport()
    {
        Service mine = local({song("1", "Amazing Grace")});
        mine.defaultBackground = BackgroundRef::media(QUuid::createUuid());
        overrides::setBackground(mine.items[0].overrides, BackgroundRef::media(QUuid::createUuid()));
        const ReimportResult r = mergeReimport(mine, import({song("1", "Amazing Grace", {"Chorus"})}));
        QCOMPARE(kinds(r), QList<CK>{CK::Changed});
        QCOMPARE(r.service.defaultBackground, mine.defaultBackground);
        QCOMPARE(overrideBackground(r.service.items[0].overrides).mediaAsset(), overrideBackground(mine.items[0].overrides).mediaAsset());
    }

    // Planning Center's new length applies (#562), but the operator's own length still overrides it.
    void aChangedLengthAppliesAndTheOperatorsStays()
    {
        PcoItem welcome = plain("1", "Welcome"), sermon = plain("2", "Sermon");
        welcome.lengthSeconds = 120;
        sermon.lengthSeconds = 1800;
        Service mine = local({welcome, sermon});
        overrides::setOwnPlannedSeconds(mine.items[1].overrides, 1500);
        welcome.lengthSeconds = 180;
        sermon.lengthSeconds = 2100;
        const ReimportResult r = mergeReimport(mine, import({welcome, sermon}));
        QCOMPARE(plannedSeconds(r.service.items[0]), 180);
        QCOMPARE(plannedSeconds(r.service.items[1]), 1500);
        ServiceItem followsPlan = r.service.items[1];
        overrides::setOwnPlannedSeconds(followsPlan.overrides, std::nullopt);
        QCOMPARE(plannedSeconds(followsPlan), 2100);
    }

    void anotherSongInItsPlaceNeedsASongAgain()
    {
        Service mine = local({song("1", "Amazing Grace")});
        mine.items[0].kind = Kind::Song;
        mine.items[0].ref = QUuid::createUuid();
        mine.items[0].overrides = QJsonObject{{"background", "blue-motion"}};
        PcoItem other = song("1", "Be Thou My Vision");
        other.song->id = "s-other";
        const ReimportResult r = mergeReimport(mine, import({other}));
        QCOMPARE(r.service.items[0].kind, Kind::Placeholder);
        QVERIFY(r.service.items[0].ref.isNull());
        QCOMPARE(r.service.items[0].overrides, mine.items[0].overrides);
        QCOMPARE(kinds(r), (QList<CK>{CK::Relink, CK::Changed}));
        QCOMPARE(r.summary(), QStringLiteral("1 changed, 1 needs a song again."));
    }

    // The operator's order was for the old song, so it goes with it, and the line says so (#596). The two songs'
    // orders can have the same labels, and then Planning Center's order didn't change.
    void anotherSongInItsPlaceDropsTheEditedOrder_data()
    {
        QTest::addColumn<QStringList>("edited");
        QTest::addColumn<QStringList>("now");
        QTest::addColumn<bool>("said");
        const QStringList planned{"Intro", "Verse 1", "Chorus"}, added = planned + QStringList{"Bridge"};
        const QStringList another{"Verse 1", "Chorus", "Verse 2"};
        QTest::newRow("another order") << added << another << true;
        QTest::newRow("the same labels") << added << planned << true;
        QTest::newRow("no order") << added << QStringList() << true;
        QTest::newRow("an arrangement was picked") << QStringList() << another << true;
        QTest::newRow("edited to the new order") << another << another << false;
        QTest::newRow("not edited") << planned << another << false;
    }

    void anotherSongInItsPlaceDropsTheEditedOrder()
    {
        QFETCH(QStringList, edited);
        QFETCH(QStringList, now);
        QFETCH(bool, said);
        const QStringList planned{"Intro", "Verse 1", "Chorus"};
        Service mine = local({song("1", "Amazing Grace", planned)});
        mine.items[0].kind = Kind::Song;
        mine.items[0].ref = QUuid::createUuid();
        mine.items[0].customSequence = edited;
        PcoItem other = song("1", "Amazing Grace", now);   // so only the order can change
        other.song->id = "s-other";
        const ReimportResult r = mergeReimport(mine, import({other}));
        QCOMPARE(r.service.items[0].customSequence, now);
        QVERIFY(!kinds(r).contains(CK::KeptEdit));
        QCOMPARE(r.changes[0].kind, CK::Relink);
        QCOMPARE(r.changes[0].detail, said ? QStringLiteral("Your changes to the old song's order aren't kept.") : QString());
        const std::optional<ReimportChange> line = changeFor(r, "sequence");
        QCOMPARE(line.has_value(), edited == planned);   // an order nobody edited just changes
    }

    // An item is a placeholder again once its song is deleted from the library. Its order stays, for the same song.
    void aDeletedSongsOrderIsForThatSong_data()
    {
        QTest::addColumn<bool>("anotherSong");
        QTest::addColumn<bool>("edited");
        QTest::addColumn<bool>("kept");
        QTest::addColumn<QList<CK>>("lines");
        QTest::newRow("another song, edited") << true << true << false << QList<CK>{CK::Relink};
        QTest::newRow("another song, not edited") << true << false << false << QList<CK>{CK::Changed};
        QTest::newRow("the same song, edited") << false << true << true << QList<CK>{CK::KeptEdit};
        QTest::newRow("the same song, not edited") << false << false << false << QList<CK>{CK::Changed};
    }

    void aDeletedSongsOrderIsForThatSong()
    {
        QFETCH(bool, anotherSong);
        QFETCH(bool, edited);
        QFETCH(bool, kept);
        QFETCH(QList<CK>, lines);
        Service mine = local({song("1", "Amazing Grace", {"Intro", "Verse 1", "Chorus"})});
        QCOMPARE(mine.items[0].kind, Kind::Placeholder);
        if (edited)
            mine.items[0].customSequence << "Bridge";
        const QStringList order = mine.items[0].customSequence, now{"Verse 1", "Chorus", "Verse 2"};
        PcoItem fresh = song("1", "Amazing Grace", now);
        if (anotherSong)
            fresh.song->id = "s-other";
        const ReimportResult r = mergeReimport(mine, import({fresh}));
        QCOMPARE(r.service.items[0].customSequence, kept ? order : now);
        QCOMPARE(kinds(r), lines);
        if (lines.first() == CK::Relink)
            QCOMPARE(r.changes[0].detail, QStringLiteral("Your changes to the old song's order aren't kept."));
        QVERIFY(r.linkable.contains(mine.items[0].id));
    }

    // The operator made the item a text slide, so another song there changes nothing about it.
    void anItemThatIsntASongAnyMoreKeepsItsOrder()
    {
        Service mine = local({song("1", "Amazing Grace")});
        mine.items[0].kind = Kind::Text;
        const QStringList order = mine.items[0].customSequence << "Bridge";
        PcoItem other = song("1", "Amazing Grace", {"Verse 2"});
        other.song->id = "s-other";
        const ReimportResult r = mergeReimport(mine, import({other}));
        QCOMPARE(r.service.items[0].kind, Kind::Text);
        QCOMPARE(r.service.items[0].customSequence, order);
        QVERIFY(!kinds(r).contains(CK::Relink));
    }

    void aRemovedItemIsFlaggedAndCanComeBack()
    {
        const QList<PcoItem> plan{plain("1", "Welcome"), song("2", "Amazing Grace"), plain("3", "Sermon")};
        Service mine = local(plan);
        mine.items[1].overrides = QJsonObject{{"background", "blue-motion"}};
        const ReimportResult r = mergeReimport(mine, import({plan[0], plan[2]}));
        QCOMPARE(titles(r.service), (QStringList{"Welcome", "Amazing Grace", "Sermon"}));
        QVERIFY(r.service.items[1].pcoRemoved);
        QCOMPARE(r.service.items[1].overrides, mine.items[1].overrides);
        QCOMPARE(kinds(r), QList<CK>{CK::Removed});
        QVERIFY(mergeReimport(r.service, import({plan[0], plan[2]})).upToDate());   // said once

        const ReimportResult back = mergeReimport(r.service, import(plan));
        QVERIFY(!back.service.items[1].pcoRemoved);
        QCOMPARE(kinds(back), QList<CK>{CK::Restored});
    }

    void newItemsGoWherePlanningCenterPutsThem()
    {
        const Service mine = local({plain("1", "Welcome"), plain("3", "Sermon")});
        const ReimportResult r = mergeReimport(mine, import({plain("1", "Welcome"), song("2", "Amazing Grace"), plain("3", "Sermon")}));
        QCOMPARE(titles(r.service), (QStringList{"Welcome", "Amazing Grace", "Sermon"}));
        QCOMPARE(r.service.items[1].kind, Kind::Placeholder);
        QVERIFY(!r.service.items[1].id.isNull());
        QCOMPARE(kinds(r), QList<CK>{CK::Added});
    }

    void anItemTheOperatorAddedStaysAfterItsNeighbour()
    {
        Service mine = local({plain("1", "Welcome"), song("2", "Amazing Grace"), plain("3", "Sermon")});
        ServiceItem notice;
        notice.id = QUuid::createUuid();
        notice.kind = Kind::Text;
        notice.title = "Announcements";
        mine.items.insert(1, notice);   // after Welcome
        const ReimportResult r = mergeReimport(mine, import({song("2", "Amazing Grace"), plain("3", "Sermon"), plain("1", "Welcome")}));
        QCOMPARE(titles(r.service), (QStringList{"Amazing Grace", "Sermon", "Welcome", "Announcements"}));
        QCOMPARE(r.service.items[3], notice);
    }

    void planningCentersReorderApplies()
    {
        const Service mine = local({plain("1", "A"), plain("2", "B"), plain("3", "C")});
        const ReimportResult r = mergeReimport(mine, import({plain("3", "C"), plain("1", "A"), plain("2", "B")}));
        QCOMPARE(titles(r.service), (QStringList{"C", "A", "B"}));
        QCOMPARE(kinds(r), QList<CK>{CK::Moved});
        QCOMPARE(r.summary(), QStringLiteral("1 moved."));
    }

    // t4's decision on #56: the operator's move is an edit like any other.
    void theOperatorsMoveIsKept()
    {
        Service mine = local({plain("1", "A"), plain("2", "B"), plain("3", "C"), plain("4", "D")});
        mine.items.move(3, 0);   // D A B C
        const ReimportResult same = mergeReimport(mine, import({plain("1", "A"), plain("2", "B"), plain("3", "C"), plain("4", "D")}));
        QCOMPARE(titles(same.service), (QStringList{"D", "A", "B", "C"}));
        QVERIFY(same.upToDate());
        QCOMPARE(same.movedByOperator, QStringList{"4"});

        // Planning Center swaps A and B, and moves D too: A and B swap, D stays first.
        const ReimportResult both = mergeReimport(mine, import({plain("2", "B"), plain("4", "D"), plain("1", "A"), plain("3", "C")}));
        QCOMPARE(titles(both.service), (QStringList{"D", "B", "A", "C"}));
        QVERIFY(kinds(both).contains(CK::KeptPosition));
        QVERIFY(kinds(both).contains(CK::Moved));
    }

    // t4's decision on #56: deleting an imported item is a local edit too.
    void aDeletedItemStaysDeleted()
    {
        const QList<PcoItem> plan{plain("1", "Welcome"), song("2", "Amazing Grace"), plain("3", "Sermon")};
        Service mine = local(plan);
        mine.removedPcoItems = {{"2", mine.items[1].importSnapshot}};
        mine.items.removeAt(1);

        // Unchanged, though renumbered: nothing to say.
        const ReimportResult same = mergeReimport(mine, import({plain("1", "Welcome"), plain("4", "Notices"), song("2", "Amazing Grace"), plain("3", "Sermon")}));
        QCOMPARE(titles(same.service), (QStringList{"Welcome", "Notices", "Sermon"}));
        QCOMPARE(kinds(same), QList<CK>{CK::Added});
        QCOMPARE(same.service.removedPcoItems.size(), 1);

        // Changed: said, not added, until the operator asks.
        const QList<PcoItem> changed{plain("1", "Welcome"), song("2", "Amazing Grace", {"Chorus"}), plain("3", "Sermon")};
        const ReimportResult told = mergeReimport(mine, import(changed));
        QCOMPARE(titles(told.service), (QStringList{"Welcome", "Sermon"}));
        QCOMPARE(kinds(told), QList<CK>{CK::ChangedButDeleted});
        QCOMPARE(told.changes[0].pcoItemId, QStringLiteral("2"));
        QCOMPARE(told.changes[0].detail, QStringLiteral("changed in Planning Center; you removed it"));
        QCOMPARE(told.summary(), QStringLiteral("1 you removed changed in Planning Center."));
        QVERIFY(mergeReimport(told.service, import(changed)).upToDate());   // said once

        const ReimportResult back = mergeReimport(mine, import(changed), ReimportOptions{{"2"}, {}});
        QCOMPARE(titles(back.service), (QStringList{"Welcome", "Amazing Grace", "Sermon"}));
        QVERIFY(back.service.removedPcoItems.isEmpty());
        QCOMPARE(kinds(back), QList<CK>{CK::Added});

        // Gone from Planning Center too: forgotten.
        const ReimportResult gone = mergeReimport(mine, import({plain("1", "Welcome"), plain("3", "Sermon")}));
        QVERIFY(gone.service.removedPcoItems.isEmpty());
        // Review of #103 (M5): nothing to show, but forgetting the record is a change to save.
        QVERIFY(gone.changes.isEmpty());
        QVERIFY(gone.needsSave);
        QVERIFY(!gone.upToDate());
        QCOMPARE(gone.summary(), QStringLiteral("Nothing to review. Apply saves Planning Center's latest details."));
    }

    // Review of #103 (H1): what couldn't be read is never taken as a change.
    void anUnreadableItemIsLeftAsItWas()
    {
        const QList<PcoItem> plan{song("1", "Amazing Grace"), plain("2", "Welcome"), plain("3", "Sermon")};
        Service mine = local(plan);
        mine.items[0].kind = Kind::Song;
        mine.items[0].ref = QUuid::createUuid();
        mine.removedPcoItems = {{"3", mine.items[2].importSnapshot}};
        mine.items.removeAt(2);

        PcoItem noSong = song("1", "Amazing Grace");
        noSong.song.reset();   // its song record was missing from the answer
        ReimportOptions o;
        o.unreadable.ids = {"1", "2", "3"};   // 2 and 3 were left out altogether
        const ReimportResult r = mergeReimport(mine, import({noSong}), o);
        QCOMPARE(r.service.items, mine.items);
        QCOMPARE(r.service.removedPcoItems, mine.removedPcoItems);
        QCOMPARE(kinds(r), (QList<CK>{CK::Unreadable, CK::Unreadable}));

        // A record with no id: anything missing may be it, so nothing is taken as removed.
        ReimportOptions noId;
        noId.unreadable.withoutId = true;
        const ReimportResult unsure = mergeReimport(mine, import({plan[0]}), noId);
        QVERIFY(!unsure.service.items[1].pcoRemoved);
        QCOMPARE(unsure.service.removedPcoItems, mine.removedPcoItems);
        QCOMPARE(kinds(unsure), QList<CK>{CK::Unreadable});
        QVERIFY(unsure.changes[0].itemId.isNull());
    }

    // Review of #103 (H2): only a linked library song gives way to Planning Center's new song.
    void aBlankSlideIsKeptWhenTheSongChanges()
    {
        Service mine = local({song("1", "Amazing Grace")});
        mine.items[0].kind = Kind::Text;   // left as a blank slide
        PcoItem other = song("1", "Amazing Grace");
        other.song->id = "s-other";
        const ReimportResult r = mergeReimport(mine, import({other}));
        QCOMPARE(r.service.items[0].kind, Kind::Text);
        QCOMPARE(kinds(r), QList<CK>{CK::KeptEdit});
        QCOMPARE(r.changes[0].detail, QStringLiteral("kept your text; Planning Center has another song here"));
    }

    // Review of #103 (H3): with no snapshot there's nothing to tell the operator's work from.
    void anItemWithNoSnapshotKeepsEverything()
    {
        Service mine = local({plain("1", "A"), song("2", "Amazing Grace"), plain("3", "C")});
        mine.items[1].kind = Kind::Song;
        mine.items[1].ref = QUuid::createUuid();
        mine.items[1].importSnapshot = {};
        mine.items.move(1, 0);   // and its place: it can't be compared either
        PcoItem renamed = song("2", "Amazing Grace (Live)");
        renamed.song->id = "s-other";
        const ReimportResult r = mergeReimport(mine, import({plain("1", "A"), renamed, plain("3", "C")}));
        QCOMPARE(titles(r.service), (QStringList{"Amazing Grace", "A", "C"}));
        QCOMPARE(r.service.items[0].kind, Kind::Song);
        QCOMPARE(r.service.items[0].ref, mine.items[0].ref);
        QCOMPARE(kinds(r), (QList<CK>{CK::KeptEdit, CK::KeptEdit}));   // what it shows, and its title
        QVERIFY(!r.service.items[0].importSnapshot.isEmpty());   // compared from now on
        QVERIFY(mergeReimport(r.service, import({plain("1", "A"), renamed, plain("3", "C")})).upToDate());
    }

    // Review of #103 (M4): of copies, the lowest item id is Planning Center's, whatever the order.
    void aCopyStaysTheOperatorsOwn()
    {
        Service mine = local({plain("1", "Welcome")});
        ServiceItem copy = mine.items[0];
        copy.id = QUuid::createUuid();
        copy.title = "Welcome (again)";
        mine.items << copy;
        const QUuid planningCenters = std::min(mine.items[0].id, copy.id);
        for (int round = 0; round < 2; ++round) {
            mine.items.move(0, 1);
            const ReimportResult r = mergeReimport(mine, import({plain("1", "Welcome!")}));
            for (const ServiceItem &it : r.service.items) {
                const ServiceItem &was = *std::find_if(mine.items.cbegin(), mine.items.cend(),
                                                       [&](const ServiceItem &x) { return x.id == it.id; });
                if (it.id == planningCenters)
                    QVERIFY(it.title == "Welcome!" || was.title == "Welcome (again)");
                else
                    QCOMPARE(it, was);
            }
        }
    }

    // Tied `sequence` numbers: the operator's move between the two isn't lost next time.
    void tiedPositionsKeepTheOperatorsMove()
    {
        QList<PcoItem> plan = numbered({plain("1", "A"), plain("2", "B"), plain("3", "C")});
        plan[1].position = plan[0].position;
        PcoPlanItems items;
        items.items = plan;
        PcoPlan p;
        p.id = "70001";
        Service mine = serviceFromPlan({"900", "Sunday"}, p, items, QDateTime::currentDateTimeUtc()).service;
        for (ServiceItem &it : mine.items)
            it.id = QUuid::createUuid();
        mine.items.move(1, 0);   // B before A
        const Service fresh = serviceFromPlan({"900", "Sunday"}, p, items, QDateTime::currentDateTimeUtc()).service;
        const ReimportResult once = mergeReimport(mine, fresh);
        QCOMPARE(titles(once.service), (QStringList{"B", "A", "C"}));
        const ReimportResult twice = mergeReimport(once.service, fresh);
        QCOMPARE(titles(twice.service), (QStringList{"B", "A", "C"}));
        QVERIFY(twice.upToDate());
    }

    // Second review of #103 (H1): old snapshots have no `order`, so tied numbers don't say
    // which came first; the operator's order of them stands.
    void oldTiedSnapshotsKeepTheOperatorsOrder()
    {
        QList<PcoItem> plan = numbered({plain("1", "A"), plain("2", "B"), plain("3", "C")});
        plan[1].position = plan[0].position;
        PcoPlanItems items;
        items.items = plan;
        PcoPlan p;
        p.id = "70001";
        Service mine = serviceFromPlan({"900", "Sunday"}, p, items, QDateTime::currentDateTimeUtc()).service;
        for (ServiceItem &it : mine.items) {
            it.id = QUuid::createUuid();
            it.importSnapshot.remove("order");   // imported before `order`
        }
        mine.items.move(1, 0);   // B before A
        const Service fresh = serviceFromPlan({"900", "Sunday"}, p, items, QDateTime::currentDateTimeUtc()).service;
        QCOMPARE(titles(mergeReimport(mine, fresh).service), (QStringList{"B", "A", "C"}));
    }

    // So a proposal can be worked out again and compared before it's applied.
    void theSameInputsGiveTheSameResult()
    {
        Service mine = local({plain("1", "Welcome")});
        const Service fresh = import({plain("1", "Welcome!"), song("2", "Amazing Grace")});
        const ReimportResult a = mergeReimport(mine, fresh);
        const ReimportResult b = mergeReimport(mine, fresh);
        QCOMPARE(a.service, b.service);
        QCOMPARE(a.changes, b.changes);
        QCOMPARE(a.linkable, b.linkable);
        QVERIFY(a.linkable.contains(byPco(a.service, "2")->id));
    }

    void aSummaryCountsEachKind()
    {
        ReimportResult r;
        r.changes = {{CK::Added, {}, {}, {}, {}}, {CK::Added, {}, {}, {}, {}}, {CK::Removed, {}, {}, {}, {}},
                     {CK::KeptEdit, {}, {}, {}, {}}, {CK::KeptPosition, {}, {}, {}, {}}};
        QCOMPARE(r.summary(), QStringLiteral("2 added, 1 removed. Kept 2 of your edits."));
    }

    // #210: a reading the operator set up, Planning Center's reference changed.
    void aChangedReferenceKeepsPastedTextOutAndResetsBreaks()
    {
        Service mine = local({plain("1", "John 3:16")});
        QJsonObject &passage = mine.items[0].passage;
        itempassage::setTranslations(passage, {"KJV", "NLT"});
        itempassage::setLayout(passage, PassageLayout::SideBySide);
        QVERIFY(itempassage::setPastedText(passage, "NLT", "16 For God so loved", "John 3:16").isEmpty());
        itempassage::setBreak(passage, "JHN.3.16", SlideBreak::Before);

        const ReimportResult r = mergeReimport(mine, import({plain("1", "John 3:18")}));
        const ServiceItem &it = r.service.items[0];
        QCOMPARE(it.body, QStringLiteral("John 3:18"));
        QCOMPARE(itempassage::translations(it.passage), (QStringList{"KJV", "NLT"}));
        QCOMPARE(itempassage::layout(it.passage), PassageLayout::SideBySide);
        QCOMPARE(itempassage::pastedText(it.passage, "NLT"), QStringLiteral("16 For God so loved"));
        QVERIFY(!itempassage::pastedFits(it.passage, "NLT", it.body));
        QVERIFY(itempassage::breaks(it.passage).isEmpty());
        QCOMPARE(it.passage.value("pasted"), mine.items[0].passage.value("pasted"));   // untouched
        const std::optional<ReimportChange> reference = changeFor(r, "reference");
        QVERIFY(reference);
        QCOMPARE(reference->kind, CK::Changed);
        QCOMPARE(reference->detail,
                 QStringLiteral("John 3:16 → John 3:18; pasted NLT text is for other verses: paste it again to show it; slide breaks reset"));

        // The same plan again changes nothing.
        QVERIFY(mergeReimport(r.service, import({plain("1", "John 3:18")})).upToDate());
    }

    void aChangedReferenceSaysOnlyWhatItChanged()
    {
        Service mine = local({plain("1", "John 3:16")});
        itempassage::setBreak(mine.items[0].passage, "JHN.3.16", SlideBreak::Before);
        const ReimportResult r = mergeReimport(mine, import({plain("1", "John 3:18")}));
        const std::optional<ReimportChange> reference = changeFor(r, "reference");
        QVERIFY(reference);
        QCOMPARE(reference->detail, QStringLiteral("John 3:16 → John 3:18; slide breaks reset"));

        Service plainReading = local({plain("1", "John 3:16")});
        const ReimportResult q = mergeReimport(plainReading, import({plain("1", "John 3:18")}));
        QCOMPARE(q.service.items[0].passage, QJsonObject());
        QCOMPARE(changeFor(q, "reference")->detail, QStringLiteral("John 3:16 → John 3:18"));
    }

    // Written another way, it's the same verses: nothing pasted or moved is for other verses.
    void aReferenceRewrittenAsTheSameVersesKeepsThePassage()
    {
        Service mine = local({plain("1", "John 3:16-18")});
        QVERIFY(itempassage::setPastedText(mine.items[0].passage, "NLT", "pasted", "John 3:16-18").isEmpty());
        itempassage::setBreak(mine.items[0].passage, "JHN.3.17", SlideBreak::Before);
        const ReimportResult r = mergeReimport(mine, import({plain("1", "Jn 3:16–18")}));
        QCOMPARE(r.service.items[0].body, QStringLiteral("Jn 3:16–18"));
        QCOMPARE(r.service.items[0].passage, mine.items[0].passage);
        QCOMPARE(changeFor(r, "reference")->detail, QStringLiteral("John 3:16-18 → Jn 3:16–18"));
    }

    // No longer a reading: its pasted text isn't shown, so there's nothing to say of it; its
    // moved breaks name verses it no longer has, and resetting them is said (never silently).
    void aReadingThatBecomesAPlainItemKeepsItsText()
    {
        Service pasted = local({plain("1", "John 3:16")});
        QVERIFY(itempassage::setPastedText(pasted.items[0].passage, "NLT", "pasted", "John 3:16").isEmpty());
        const ReimportResult r = mergeReimport(pasted, import({plain("1", "Welcome")}));
        QCOMPARE(r.service.items[0].kind, Kind::Placeholder);
        QCOMPARE(r.service.items[0].passage, pasted.items[0].passage);
        QCOMPARE(changeFor(r, "reference")->detail, QStringLiteral("John 3:16 → "));

        Service moved = local({plain("1", "John 3:17")});
        itempassage::setBreak(moved.items[0].passage, "JHN.3.17", SlideBreak::Before);
        const ReimportResult q = mergeReimport(moved, import({plain("1", "Notices")}));
        QVERIFY(itempassage::breaks(q.service.items[0].passage).isEmpty());
        QCOMPARE(changeFor(q, "reference")->detail, QStringLiteral("John 3:17 → ; slide breaks reset"));
    }

    // Review #210: a reading that's a plain item for a week, then a reading of other verses: its
    // pasted text is still for the verses it was pasted for.
    void textPastedForOtherVersesStaysOutAfterAPlainItemWeek()
    {
        Service mine = local({plain("1", "Scripture Reading: John 3:16")});
        QVERIFY(itempassage::setPastedText(mine.items[0].passage, "NLT", "16 For God so loved", "John 3:16").isEmpty());
        const ReimportResult tbd = mergeReimport(mine, import({plain("1", "Scripture Reading: TBD")}));
        QCOMPARE(tbd.service.items[0].kind, Kind::Placeholder);
        const ReimportResult r = mergeReimport(tbd.service, import({plain("1", "Scripture Reading: John 4:16")}));
        QCOMPARE(r.service.items[0].kind, Kind::Scripture);
        QCOMPARE(r.service.items[0].body, QStringLiteral("John 4:16"));
        QVERIFY(!itempassage::pastedFits(r.service.items[0].passage, "NLT", "John 4:16"));
        // And back at John 3:16 the next week, it fits again.
        const ReimportResult back = mergeReimport(r.service, import({plain("1", "Scripture Reading: John 3.16")}));
        QVERIFY(itempassage::pastedFits(back.service.items[0].passage, "NLT", back.service.items[0].body));
    }

    // Review #210 round 4: a reading whose body is empty shows its title. Planning Center's new
    // title is taken too, but the reading's reference before this merge is the old title.
    void olderPastedTextOnATitledReadingIsForItsOldTitle()
    {
        Service mine = local({plain("1", "John 3:16")});
        mine.items[0].body.clear();   // loaded from a file: the title is the reference
        mine.items[0].passage = QJsonObject{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God so loved"}}}}}};
        const ReimportResult r = mergeReimport(mine, import({plain("1", "John 4:16")}));
        QCOMPARE(readingReference(r.service.items[0]), QStringLiteral("John 4:16"));
        QVERIFY(!itempassage::pastedFits(r.service.items[0].passage, "NLT", "John 4:16"));
    }

    // Review #210 round 2: text pasted before #210 recorded what it was for, through the same week.
    void olderPastedTextStaysOutAfterAPlainItemWeek()
    {
        Service mine = local({plain("1", "Scripture Reading: John 3:16")});
        mine.items[0].passage = QJsonObject{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God so loved"}}}}}};
        const ReimportResult tbd = mergeReimport(mine, import({plain("1", "Scripture Reading: TBD")}));
        const ReimportResult r = mergeReimport(tbd.service, import({plain("1", "Scripture Reading: John 4:16")}));
        QCOMPARE(r.service.items[0].body, QStringLiteral("John 4:16"));
        QVERIFY(!itempassage::pastedFits(r.service.items[0].passage, "NLT", "John 4:16"));
        QVERIFY(itempassage::pastedFits(r.service.items[0].passage, "NLT", "John 3:16"));
    }

    // The reading is as the operator set it up wherever the reference stays theirs or the same.
    void aReadingKeepsItsPassageUnlessTheReferenceChanged()
    {
        Service mine = local({plain("1", "John 3:16"), plain("2", "Romans 8:28")});
        for (ServiceItem &it : mine.items) {
            QVERIFY(itempassage::setPastedText(it.passage, "NLT", "pasted", it.body).isEmpty());
            itempassage::setBreak(it.passage, "JHN.3.16", SlideBreak::Before);
        }
        mine.items[1].body = "Romans 8:28-39";   // the operator's own reference
        const ReimportResult r = mergeReimport(mine, import({plain("1", "John 3:16"), plain("2", "Romans 8:31")}));
        QCOMPARE(r.service.items[0].passage, mine.items[0].passage);
        QCOMPARE(r.service.items[1].body, QStringLiteral("Romans 8:28-39"));
        QCOMPARE(r.service.items[1].passage, mine.items[1].passage);
    }
};

QTEST_GUILESS_MAIN(ReimportTest)
#include "tst_reimport.moc"

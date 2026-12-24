#include "live/airguard.h"
#include "live/liveitem.h"
#include "live/livestate.h"

#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

namespace {

const QUuid kPicture = QUuid::createUuid(), kOther = QUuid::createUuid();

QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

// A song with a two-slide verse and a one-slide chorus. Default plays verse, chorus, verse.
Song joy()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy to the World";   // public domain
    s.groups = {Group{QUuid::createUuid(), "Verse", "#0078cc", {"Joy to the world", "\nLet earth receive her King\nLet every heart"}},
                Group{QUuid::createUuid(), "Chorus", "#cc0078", {"And heaven and nature sing"}}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id, s.groups[1].id, s.groups[0].id}, {}},
                      Arrangement{QUuid::createUuid(), "Short", {s.groups[0].id}, {}}};
    return s;
}

LiveItem taken(const Song &song, const QUuid &arrangement = {}) { return liveSong(song, arrangement, templateSet({}), {}); }

// An arrangement's order as the editors list it.
QVariantList sequenceOf(const Song &song, const QUuid &arrangement = {})
{
    QVariantList list;
    for (const QUuid &group : song.playOrder(arrangement))
        list << QVariantMap{{"groupId", idText(group)}};
    return list;
}

// A song's arrangements, in the form SongEditor and ArrangementEditor list them.
QVariantList arrangementsOf(const Song &song)
{
    const QUuid first = song.arrangements.isEmpty() ? QUuid() : song.arrangements.first().id;
    const QUuid byDefault = song.defaultArrangement.isNull() ? first : song.defaultArrangement;
    QVariantList list;
    for (const Arrangement &a : song.arrangements) {
        QStringList groups;
        for (const QUuid &group : a.sequence)
            groups << idText(group);
        list << QVariantMap{{"id", idText(a.id)}, {"isDefault", a.id == byDefault}, {"groupIds", groups}};
    }
    return list;
}

} // namespace

// Tests which edits change what's on air (#514, #530, #558, #567, #580).
class AirGuardTest : public QObject
{
    Q_OBJECT

private slots:
    void onlyEditsThatReachTheLiveSlideChangeAir()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        const QString id = idText(song.id), verse = idText(song.groups[0].id), chorus = idText(song.groups[1].id);
        const QString another = idText(QUuid::createUuid());
        QVERIFY(!guard.onAir().removing(id, verse + "/1"));
        QVERIFY(!guard.onAir().removingGroup(id, verse));

        QVERIFY(live.show(taken(song), 1));   // the verse's second slide
        const OnAir on = guard.onAir();
        QCOMPARE(on.name, QStringLiteral("Let earth receive her King"));
        QVERIFY(on.removing(id, verse + "/1"));
        QVERIFY(on.removing(id, verse + "/0"));   // it renumbers the live slide
        QVERIFY(!on.removing(id, chorus + "/0"));
        QVERIFY(on.insertingAfter(id, verse + "/0"));
        QVERIFY(!on.insertingAfter(id, verse + "/1"));
        QVERIFY(on.disabling({{another, QStringList{"x/0"}}, {id, QStringList{chorus + "/0", verse + "/1"}}}));
        QVERIFY(!on.disabling({{id, QStringList{verse + "/0"}}}));
        QVERIFY(!on.disabling({{another, QStringList{verse + "/1"}}}));
        QVERIFY(on.removingGroup(id, verse));
        QVERIFY(!on.removingGroup(id, chorus));
        QVERIFY(!on.removingGroup(another, verse));
    }

    // Only an edit to the live arrangement counts, and only if it leaves no step of the live group.
    void takingAStepOutChangesAirOnlyIfItWasTheLastOne()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        const QUuid main = song.arrangements[0].id, brief = song.arrangements[1].id;
        const QString verse = idText(song.groups[0].id), chorus = idText(song.groups[1].id);
        const auto changes = [&](const QUuid &arrangement, const QString &group) {
            const QString id = arrangement.isNull() ? QString() : idText(arrangement);
            return guard.onAir().removingStep(idText(song.id), id, group, sequenceOf(song, arrangement), arrangementsOf(song));
        };
        QVERIFY(live.show(taken(song), 0));
        QVERIFY(!changes(main, verse));   // it plays twice
        QVERIFY(live.show(taken(song), 2));   // the chorus
        QVERIFY(changes(main, chorus));
        QVERIFY(!changes(main, verse));
        QVERIFY(live.show(taken(song), 0));
        QVERIFY(!changes(brief, verse));   // its only step there, but another arrangement is live
        QVERIFY(live.show(taken(song, brief), 0));
        QVERIFY(changes(brief, verse));

        // The same goes for the song's default, and for a live item whose own arrangement was deleted.
        song.defaultArrangement = brief;
        QVERIFY(live.show(taken(song), 0));
        QVERIFY(changes(brief, verse));
        QVERIFY(live.show(taken(song, QUuid::createUuid()), 0));
        QVERIFY(changes(brief, verse));

        // With no arrangement, the groups play in order. The editor makes an arrangement for its first change.
        song.arrangements.clear();
        QVERIFY(live.show(taken(song), 2));
        QVERIFY(changes({}, chorus));
    }

    // A song taken live from the library stays as it went live while its arrangements are edited, and catches up
    // at the next change to a slide's settings. A question must come before the edit that takes the slide out.
    void anEditTheLiveCopyDoesntHaveYetCounts()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        const QString id = idText(song.id), verse = idText(song.groups[0].id), chorus = idText(song.groups[1].id);

        // The verse plays twice in the live copy, but the operator has taken one of its steps out already.
        QVERIFY(live.show(taken(song), 0));
        song.arrangements[0].sequence.removeLast();
        QVERIFY(guard.onAir().removingStep(id, idText(song.arrangements[0].id), verse, sequenceOf(song), arrangementsOf(song)));

        // The song had no arrangement, and the first edit made "Default".
        song.arrangements.clear();
        QVERIFY(live.show(taken(song), 2));   // the chorus
        const Arrangement made{QUuid::createUuid(), "Default", {song.groups[1].id, song.groups[0].id}, {}};
        song.arrangements = {made};
        QVERIFY(guard.onAir().removingStep(id, idText(made.id), chorus, sequenceOf(song), arrangementsOf(song)));
        // Another item's Planning Center order is never the live one.
        QVERIFY(!guard.onAir().removingItemStep(id, idText(made.id), chorus, sequenceOf(song)));

        // The live copy catches up, and the slide would indeed go.
        song.arrangements[0].sequence.removeFirst();
        QVERIFY(live.update(taken(song)));
        QVERIFY(live.currentSlide()->groupId != song.groups[1].id);
    }

    // The operator picks another default in Show or in Edit, and the live copy still has the old one (#590).
    void aNewDefaultTheLiveCopyDoesntHaveYetCounts()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        const QUuid full = song.arrangements[0].id, brief = song.arrangements[1].id;
        const QUuid verse = song.groups[0].id, chorus = song.groups[1].id;
        song.arrangements[1].sequence = {verse, chorus};
        song.defaultArrangement = full;
        const auto changes = [&](const QUuid &arrangement, const QUuid &group) {
            return guard.onAir().removingStep(idText(song.id), idText(arrangement), idText(group),
                                              sequenceOf(song, arrangement), arrangementsOf(song));
        };
        QVERIFY(live.show(taken(song), 2));   // the chorus
        QVERIFY(!changes(brief, chorus));

        song.defaultArrangement = brief;
        QVERIFY(changes(brief, chorus));
        QVERIFY(changes(full, chorus));   // the live copy still plays it
        QVERIFY(!changes(brief, verse));
        song.arrangements[1].sequence << chorus;
        QVERIFY(!changes(brief, chorus));   // it plays twice

        // Once the live copy updates, the slide would go.
        song.arrangements[1].sequence = {verse};
        QVERIFY(live.update(taken(song)));
        QVERIFY(live.currentSlide()->groupId != chorus);
    }

    // The live service item plays its own arrangement or its Planning Center order.
    void aNewDefaultCountsOnlyIfTheItemWillPlayIt()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        const QUuid full = song.arrangements[0].id, brief = song.arrangements[1].id, chorus = song.groups[1].id;
        song.arrangements[1].sequence = {chorus};
        const auto changes = [&](const QUuid &arrangement) {
            return guard.onAir().removingStep(idText(song.id), arrangement.isNull() ? QString() : idText(arrangement),
                                              idText(chorus), sequenceOf(song, arrangement), arrangementsOf(song));
        };
        QVERIFY(live.show(taken(song, brief), 0));
        QVERIFY(!changes(full));   // the item keeps its own arrangement

        // The item's arrangement was deleted. The live copy still has it because the library was busy.
        const Song before = song;
        song.arrangements.removeLast();
        QVERIFY(changes(full));
        song.arrangements.clear();   // then the groups play in order
        QVERIFY(changes({}));

        // An item on its own Planning Center order doesn't play the song's default.
        song = before;
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Song;
        item.ref = song.id;
        item.customSequence = {"Chorus", "Verse"};
        QVERIFY(live.show(liveItem(item, song, templateSet({}), {}), 0));
        song.defaultArrangement = brief;
        QVERIFY(!changes(brief));

        // Another song is live.
        QVERIFY(live.show(taken(joy()), 2));
        QVERIFY(!changes(brief));
    }

    // Another default counts if the live item will play it and it has no step of the live group (#591).
    void anotherDefaultWithoutTheLiveGroupChangesAir()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();   // the default plays verse, chorus, verse, and Short only the verse
        const QUuid full = song.arrangements[0].id, brief = song.arrangements[1].id, chorus = song.groups[1].id;
        const auto changes = [&](const QUuid &arrangement) {
            return guard.onAir().changingDefault(idText(song.id), idText(arrangement), arrangementsOf(song));
        };
        QVERIFY(!changes(brief));   // nothing is live
        QVERIFY(live.show(taken(song), 0));
        QVERIFY(!changes(brief));   // the verse is in Short too
        QVERIFY(live.show(taken(song), 2));   // the chorus
        QVERIFY(changes(brief));
        QVERIFY(!changes(full));   // the default already, as the first one

        // The live copy still has the old default after this change, so a third arrangement counts as well.
        song.defaultArrangement = brief;
        QVERIFY(!changes(brief));
        QVERIFY(!changes(full));
        song.arrangements << Arrangement{QUuid::createUuid(), "Verse twice", {song.groups[0].id, song.groups[0].id}, {}};
        QVERIFY(changes(song.arrangements.last().id));
        song.arrangements.last().sequence << chorus;
        QVERIFY(!changes(song.arrangements.last().id));

        // The live copy catches up, and the slide goes.
        QVERIFY(live.update(taken(song)));
        QVERIFY(live.currentSlide()->groupId != chorus);

        QVERIFY(live.show(taken(joy()), 2));   // another song
        song.defaultArrangement = full;
        QVERIFY(!changes(brief));
    }

    // A live service item follows the song's default, or plays its own arrangement or Planning Center order.
    void anotherDefaultCountsOnlyIfTheItemFollowsIt()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        const QUuid full = song.arrangements[0].id, brief = song.arrangements[1].id;
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Song;
        item.ref = song.id;
        const auto take = [&](int slide) { return live.show(liveItem(item, song, templateSet({}), {}), slide); };
        const auto changes = [&] {
            return guard.onAir().changingDefault(idText(song.id), idText(brief), arrangementsOf(song));
        };
        QVERIFY(take(2));   // the chorus
        QVERIFY(changes());
        item.arrangement = full;
        QVERIFY(take(2));
        QVERIFY(!changes());
        item.customSequence = {"Chorus", "Verse"};
        item.arrangement = {};
        QVERIFY(take(0));
        QVERIFY(!changes());

        // The item's own arrangement was deleted, so it follows the default.
        item.customSequence.clear();
        item.arrangement = QUuid::createUuid();
        QVERIFY(take(2));
        QVERIFY(changes());
    }

    // The bar's menu also picks the arrangement of one service item. If that item is live, its slide changes at once.
    void anotherArrangementForTheLiveItemChangesAir()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        const QUuid full = song.arrangements[0].id, brief = song.arrangements[1].id;
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Song;
        item.ref = song.id;
        const auto take = [&](int slide) { return live.show(liveItem(item, song, templateSet({}), {}), slide); };
        const auto changes = [&](const QString &arrangement) {
            return guard.onAir().changingItemArrangement(idText(item.id), arrangement, arrangementsOf(song));
        };
        const QString followDefault = "__default__";   // the menu's entry, not an arrangement's id
        QVERIFY(take(2));   // the chorus
        QVERIFY(changes(idText(brief)));
        QVERIFY(!changes(idText(full)));
        QVERIFY(!guard.onAir().changingItemArrangement(idText(QUuid::createUuid()), idText(brief), arrangementsOf(song)));

        item.arrangement = full;
        QVERIFY(take(2));
        QVERIFY(!changes(followDefault));
        song.defaultArrangement = brief;
        QVERIFY(changes(followDefault));

        // An arrangement replaces the item's Planning Center order.
        item.customSequence = {"Chorus", "Verse"};
        QVERIFY(take(0));
        QVERIFY(changes(idText(brief)));
        QVERIFY(!changes(idText(full)));

        QVERIFY(live.show(taken(song, full), 2));   // live from the library, so no item is live
        QVERIFY(!changes(idText(brief)));
    }

    // A Planning Center order belongs to one service item, and goes live as an arrangement with the item's id.
    void anItemsOwnOrderIsOnlyThatItems()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        const QString id = idText(song.id), chorus = idText(song.groups[1].id), main = idText(song.arrangements[0].id);
        const auto itemWithOrder = [](const Song &song, const QStringList &order) {
            ServiceItem item;
            item.id = QUuid::createUuid();
            item.kind = ServiceItem::Kind::Song;
            item.ref = song.id;
            item.customSequence = order;
            return liveItem(item, song, templateSet({}), {});
        };
        const QString another = idText(QUuid::createUuid());
        const QVariantList order{QVariantMap{{"groupId", chorus}}, QVariantMap{{"groupId", idText(song.groups[0].id)}}};

        // The live item plays the default, and another item with this song has its own order.
        const LiveItem plain = itemWithOrder(song, {});
        QVERIFY(live.show(plain, 2));   // the chorus
        QVERIFY(!guard.onAir().removingItemStep(id, another, chorus, order));
        QVERIFY(!guard.onAir().removingItemStep(id, idText(plain.id()), chorus, order));
        QVERIFY(guard.onAir().removingStep(id, main, chorus, sequenceOf(song), arrangementsOf(song)));

        // The live item has its own order. Only an edit to that order counts.
        const LiveItem ordered = itemWithOrder(song, {"Chorus", "Verse"});
        QCOMPARE(ordered.arrangement, ordered.id());
        QVERIFY(live.show(ordered, 0));
        QVERIFY(guard.onAir().removingItemStep(id, idText(ordered.id()), chorus, order));
        QVERIFY(!guard.onAir().removingItemStep(id, another, chorus, order));
        QVERIFY(!guard.onAir().removingStep(id, main, chorus, sequenceOf(song), arrangementsOf(song)));

        // The same for a song with no saved arrangements.
        song.arrangements.clear();
        const LiveItem only = itemWithOrder(song, {"Chorus", "Verse"});
        QVERIFY(live.show(only, 0));
        QVERIFY(guard.onAir().removingItemStep(id, idText(only.id()), chorus, order));
        QVERIFY(!guard.onAir().removingItemStep(id, another, chorus, order));
        QVERIFY(!guard.onAir().removingStep(id, "", chorus, sequenceOf(song), arrangementsOf(song)));
    }

    // arrangementPlayed copies the fallbacks of Song::playOrder, so they must agree.
    void theArrangementPlayedIsTheOneThePlayOrderUses()
    {
        const auto agrees = [](const Song &song, const QUuid &id) {
            const Arrangement *played = song.arrangement(arrangementPlayed(song, id));
            QList<QUuid> expected;
            for (const Group &g : song.groups)
                expected << g.id;
            return song.playOrder(id) == (played ? played->sequence : expected);
        };
        Song song = joy();
        const QUuid first = song.arrangements[0].id, second = song.arrangements[1].id, deleted = QUuid::createUuid();
        QCOMPARE(arrangementPlayed(song, second), second);   // the item's own
        QCOMPARE(arrangementPlayed(song, {}), first);        // no default: the first
        QCOMPARE(arrangementPlayed(song, deleted), first);
        for (const QUuid &id : {second, QUuid(), deleted})
            QVERIFY(agrees(song, id));
        song.defaultArrangement = second;
        QCOMPARE(arrangementPlayed(song, {}), second);
        QCOMPARE(arrangementPlayed(song, deleted), second);
        for (const QUuid &id : {first, QUuid(), deleted})
            QVERIFY(agrees(song, id));
        song.defaultArrangement = deleted;
        QCOMPARE(arrangementPlayed(song, {}), first);
        QVERIFY(agrees(song, {}));
        song.arrangements.clear();
        QCOMPARE(arrangementPlayed(song, second), QUuid());
        for (const QUuid &id : {second, QUuid()})
            QVERIFY(agrees(song, id));
    }

    // Once no part of the slide is up, it isn't on air, although the stage still shows it, dimmed.
    void aClearedSlideIsntOnAir()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        const QString id = idText(song.id), key = idText(song.groups[0].id) + "/0";
        const auto onAir = [&] { return guard.onAir().removing(id, key); };
        QVERIFY(live.show(taken(song), 0));
        QSignalSpy changed(&guard, &AirGuard::changed);
        live.clearText();
        QVERIFY(!onAir());
        QCOMPARE(changed.count(), 1);
        QVERIFY(!guard.onAir().insertingAfter(id, key) && !guard.onAir().disabling({{id, QStringList{key}}}));
        QVERIFY(!guard.onAir().removingGroup(id, idText(song.groups[0].id)));
        QVERIFY(live.show(taken(song), 0));
        QVERIFY(onAir());
        live.clearAll();
        QVERIFY(!onAir());

        // A message on the stage isn't part of the slide.
        const StageMessage wrapUp{.id = QUuid::createUuid(), .text = "Wrap up"};
        live.stageMessage()->setSaved({wrapUp});
        QVERIFY(live.stageMessage()->show(wrapUp.id));
        QVERIFY(!onAir());
    }

    // The slide's own background is part of the slide, but a background the operator picked isn't.
    void aSlideWhoseBackgroundIsUpIsOnAir()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        const QString id = idText(song.id), key = idText(song.groups[0].id) + "/0";
        LiveItem item = taken(song);
        item.slides[0].background = SlideBackground{BackgroundRef::media(kPicture), {}, SlideBackground::Source::Slide};
        QVERIFY(live.show(item, 0));
        live.clearText();
        QVERIFY(guard.onAir().removing(id, key));
        QVERIFY(live.setBackground(BackgroundRef::media(kOther), {}));
        QVERIFY(!guard.onAir().removing(id, key));
    }

    // Under black only the stage shows the slide. The audience output shows it again afterwards.
    void aCoveredSlideIsStillOnAir()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        const QString id = idText(song.id), key = idText(song.groups[0].id) + "/0";
        QVERIFY(live.show(taken(song), 0));
        live.goToBlack();
        QVERIFY(guard.onAir().removing(id, key));
        live.goToBlack();
        live.setLogo(QUuid::createUuid());
        QVERIFY(live.goToLogo());
        QVERIFY(guard.onAir().removing(id, key));
        live.clearText();   // under the logo
        QVERIFY(!guard.onAir().removing(id, key));
    }

    // The audience doesn't see it, but the livestream shows it.
    void aLowerThirdOnlyOnTheLivestreamIsOnAir()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        const QString id = idText(song.id), key = idText(song.groups[0].id) + "/0";
        LiveItem item = taken(song);
        for (LiveSlide &s : item.slides) {
            s.lowerThird = std::exchange(s.content, std::nullopt);
            s.lowerThird->route = LowerThirdRoute::Livestream;
        }
        QVERIFY(live.show(item, 0));
        QVERIFY(guard.onAir().removing(id, key));
        live.clearLowerThird();
        QVERIFY(!guard.onAir().removing(id, key));
    }
};

QTEST_MAIN(AirGuardTest)
#include "tst_airguard.moc"

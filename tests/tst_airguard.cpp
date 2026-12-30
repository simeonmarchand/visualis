#include "live/airguard.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "service/itemorder.h"
#include "template/overrides.h"

#include <QSignalSpy>
#include <QtTest>

#include <functional>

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

// The song as a service item. `order` is its Planning Center order.
LiveItem inService(const Song &song, const QStringList &order = {})
{
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Song;
    item.ref = song.id;
    item.customSequence = order;
    return liveItem(item, song, templateSet({}), {});
}

using SongEdit = std::function<void(Song &)>;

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
    for (const Arrangement &a : song.arrangements)
        list << QVariantMap{{"id", idText(a.id)}, {"isDefault", a.id == byDefault}, {"groupIds", stepGroupIds(a.sequence)}};
    return list;
}

} // namespace

// Tests which edits change what's on air (#514, #530, #558, #567, #580, #595, #597).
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
        QVERIFY(!guard.onAir().changingItemOrder(idText(QUuid::createUuid()), {}));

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

    // A new default takes the live slide off if the live item will play it and it has no step of the live group (#591).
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
        QVERIFY(!changes(QUuid::createUuid()));   // deleted while the question was open

        // The live copy still has the old default after this change, so a third arrangement takes the slide off too.
        song.defaultArrangement = brief;
        QVERIFY(!changes(brief));
        QVERIFY(!changes(full));
        song.arrangements << Arrangement{QUuid::createUuid(), "Verse twice", {song.groups[0].id, song.groups[0].id}, {}};
        QVERIFY(changes(song.arrangements.last().id));
        song.arrangements.last().sequence << chorus;
        QVERIFY(!changes(song.arrangements.last().id));

        // The live copy catches up, and the slide leaves the screen.
        QVERIFY(live.update(taken(song)));
        QVERIFY(live.currentSlide()->groupId != chorus);

        QVERIFY(live.show(taken(joy()), 2));   // another song
        song.defaultArrangement = full;
        QVERIFY(!changes(brief));
    }

    // A live service item plays the song's default, its own arrangement, or its Planning Center order.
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
        item.arrangement = QUuid();
        QVERIFY(take(0));
        QVERIFY(!changes());

        // The item's own arrangement was deleted, so the item follows the default.
        item.customSequence.clear();
        item.arrangement = QUuid::createUuid();
        QVERIFY(take(2));
        QVERIFY(changes());
    }

    // Undo and Redo in Edit can change anything in the song, so the rule compares the song before and after (#594).
    // Each row's step goes from joy() with the edit `before` to joy() with the edit `after`.
    void aStepThatTakesTheLiveSlideAwayChangesAir_data()
    {
        QTest::addColumn<int>("slide");   // joy() plays verse/0, verse/1, chorus/0, verse/0, verse/1
        QTest::addColumn<SongEdit>("before");
        QTest::addColumn<SongEdit>("after");
        QTest::addColumn<bool>("changes");
        const auto row = [](const char *name, int slide, const SongEdit &before, const SongEdit &after, bool changes) {
            QTest::newRow(name) << slide << before << after << changes;
        };
        const SongEdit none = [](Song &) {};
        const SongEdit shortIsDefault = [](Song &s) { s.defaultArrangement = s.arrangements[1].id; };
        const SongEdit noChorusStep = [](Song &s) { s.arrangements[0].sequence.removeAt(1); };
        const SongEdit noFirstStep = [](Song &s) { s.arrangements[0].sequence.removeAt(0); };
        const SongEdit noSteps = [](Song &s) { s.arrangements[0].sequence.clear(); };
        const SongEdit noFull = [](Song &s) { s.arrangements.removeFirst(); };
        const SongEdit noChorus = [](Song &s) { s.removeGroup(s.groups[1].id); };
        const SongEdit lastDisabled = [](Song &s) {
            s.groups[0].fitSlideOverrides();
            overrides::setSlideEnabled(s.groups[0].slideOverrides[1], false);
        };
        const SongEdit firstDeleted = [](Song &s) { s.groups[0].slides.removeAt(0); };
        const SongEdit lastDeleted = [](Song &s) { s.groups[0].slides.removeAt(1); };
        const SongEdit slideAdded = [](Song &s) { s.groups[0].slides.prepend("New"); };
        const SongEdit swapped = [](Song &s) { s.groups[0].slides.move(0, 1); };

        row("another default without it", 2, none, shortIsDefault, true);
        row("another default with it", 0, none, shortIsDefault, false);
        row("its only step", 2, none, noChorusStep, true);
        row("one of its two steps", 0, none, noFirstStep, false);
        row("every step", 0, none, noSteps, true);
        row("another order", 2, none, [](Song &s) { s.arrangements[0].sequence.move(1, 0); }, false);
        row("a step in an arrangement that doesn't play", 2, none, [](Song &s) { s.arrangements[1].sequence.clear(); }, false);
        row("its arrangement", 2, none, noFull, true);
        row("an added arrangement gone", 2, [](Song &s) {
            s.arrangements = {Arrangement{QUuid::createUuid(), "All", {s.groups[0].id, s.groups[1].id}, {}}, s.arrangements[1]};
        }, noFull, true);
        row("its group", 2, none, noChorus, true);
        row("another group", 0, none, noChorus, false);
        row("another group back", 0, noChorus, none, false);
        row("disabled", 1, none, lastDisabled, true);
        row("another slide disabled", 0, none, lastDisabled, false);
        row("another slide enabled", 0, lastDisabled, none, false);
        row("deleted", 1, none, lastDeleted, true);
        row("deleted, so the next slide takes its place", 0, none, firstDeleted, true);
        row("the slide before it deleted", 1, none, firstDeleted, true);
        row("the slide after it deleted", 0, none, lastDeleted, false);
        row("a slide back before it", 0, firstDeleted, none, true);
        row("a slide back after it", 0, lastDeleted, none, false);
        row("an added slide gone from before it", 1, slideAdded, none, true);
        row("an added slide gone while it's live", 0, slideAdded, none, true);
        row("moved in its group", 0, none, swapped, true);
        row("moved back in its group", 0, swapped, none, true);
        row("deleted beside a slide with the same words", 0, [](Song &s) { s.groups[0].slides = {"Amen", "Amen"}; },
            [](Song &s) { s.groups[0].slides = {"Amen"}; }, false);
        row("its words", 0, none, [](Song &s) { s.groups[0].slides[0] = "Joy to the earth"; }, false);
        row("all the words of its group", 0, none, [](Song &s) { s.groups[0].slides = {"One", "Two"}; }, false);
        row("the next slide in its place, and a new one after it", 0, none,
            [](Song &s) { s.groups[0].slides = {s.groups[0].slides[1], "New"}; }, true);
        row("the slide before it in its place", 1, none,
            [](Song &s) { s.groups[0].slides = {"New", s.groups[0].slides[0]}; }, true);
        const SongEdit amens = [](Song &s) { s.groups[0].slides = {"Amen", "Amen"}; };
        const SongEdit oneReworded = [](Song &s) { s.groups[0].slides = {"So be it", "Amen"}; };
        row("its words, beside a slide with the same words", 0, amens, oneReworded, false);
        row("its words back, beside a slide with the same words", 0, oneReworded, amens, false);
        // A slide's own boxes have words too (#504), and only those can tell these slides apart.
        const auto boxes = [](const QString &lyrics, const QStringList &texts) {
            return SongEdit([lyrics, texts](Song &s) {
                s.groups[0].slides = QStringList(texts.size(), lyrics);
                s.groups[0].fitSlideOverrides();
                for (int i = 0; i < texts.size(); ++i)
                    overrides::setRegionText(s.groups[0].slideOverrides[i], "box", texts[i]);
            });
        };
        row("a slide back before it, both without lyrics", 0, boxes("", {"Offering"}), boxes("", {"Welcome", "Offering"}), true);
        row("a slide back before it, both with the same lyrics", 0, boxes("Amen", {"Offering"}),
            boxes("Amen", {"Welcome", "Offering"}), true);
        row("moved in its group, both without lyrics", 0, boxes("", {"Welcome", "Offering"}), boxes("", {"Offering", "Welcome"}), true);
        row("a slide back after it, both without lyrics", 0, boxes("", {"Welcome"}), boxes("", {"Welcome", "Offering"}), false);
        row("its box's words", 0, boxes("", {"Welcome", "Offering"}), boxes("", {"Good morning", "Offering"}), false);
        row("its box's first words", 0, none, [](Song &s) {
            s.groups[0].fitSlideOverrides();
            overrides::setRegionText(s.groups[0].slideOverrides[0], "box", "Welcome");
        }, false);
        // Without words, only a slide's own template or background tells it apart.
        const auto looks = [](const QList<QJsonObject> &overrides) {
            return SongEdit([overrides](Song &s) {
                s.groups[0].slides = QStringList(overrides.size(), QString());
                s.groups[0].slideOverrides = overrides;
            });
        };
        const auto own = [](const char *key, const QUuid &id) { return QJsonObject{{key, idText(id)}}; };
        const QJsonObject picture = own("background", kPicture), other = own("background", kOther);
        const QJsonObject title = own("template", kPicture), closing = own("template", kOther);
        row("moved in its group, both with only a background", 0, looks({picture, other}), looks({other, picture}), true);
        row("moved in its group, both with only a template", 0, looks({title, closing}), looks({closing, title}), true);
        row("its background, with no words", 0, looks({picture, other}), looks({{}, other}), false);
        row("its background, the same as the next slide's now", 0, looks({picture, other}), looks({other, other}), false);
        row("its template, with no words", 0, looks({title, closing}), looks({{}, closing}), false);
        row("its look", 0, none, [](Song &s) {
            s.groups[0].fitSlideOverrides();
            s.groups[0].slideOverrides[0] = QJsonObject{{"notes", "Softly"}};
            s.groups[0].defaultBackground = BackgroundRef::media(kPicture);
        }, false);
        row("the title", 0, none, [](Song &s) { s.title = "Joy"; }, false);
    }

    void aStepThatTakesTheLiveSlideAwayChangesAir()
    {
        QFETCH(int, slide);
        QFETCH(SongEdit, before);
        QFETCH(SongEdit, after);
        QFETCH(bool, changes);
        const Song song = joy();
        Song from = song, to = song;
        before(from);
        after(to);
        for (const LiveItem &item : {taken(from), inService(from)}) {
            LiveState live;
            AirGuard guard(&live);
            QVERIFY(!guard.onAir().changingSong(from, to));   // nothing is live
            QVERIFY(live.show(item, slide));
            QCOMPARE(guard.onAir().changingSong(from, to), changes);
            QVERIFY(live.show(taken(joy()), slide));   // another song
            QVERIFY(!guard.onAir().changingSong(from, to));
        }
    }

    // A service item with its own arrangement or a Planning Center order ignores the song's default. A Planning
    // Center order finds its groups by their labels, so renaming a group can remove it from the order.
    void aStepCountsOnlyIfTheLiveItemPlaysIt()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        Song brief = song, renamed = song;
        brief.defaultArrangement = song.arrangements[1].id;
        renamed.groups[1].label = "Tag";
        QVERIFY(live.show(taken(song, song.arrangements[0].id), 2));   // the chorus
        QVERIFY(!guard.onAir().changingSong(song, brief));
        QVERIFY(!guard.onAir().changingSong(song, renamed));
        QVERIFY(live.show(inService(song, {"Chorus", "Verse"}), 0));
        QVERIFY(!guard.onAir().changingSong(song, brief));
        QVERIFY(guard.onAir().changingSong(song, renamed));
    }

    // The live copy can be older than the song in Edit. A song from the library catches up later. An item whose
    // order lost all its steps keeps its old slides.
    void aStepIsJudgedByWhatsOnScreen()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        Song brief = song, briefRetitled, empty = song, emptyRetitled;
        brief.arrangements[0].sequence.removeAt(1);   // no chorus
        briefRetitled = brief;
        briefRetitled.title = "Joy";
        empty.arrangements[0].sequence.clear();
        emptyRetitled = empty;
        emptyRetitled.title = "Joy";
        const auto changes = [&](const Song &from, const Song &to) { return guard.onAir().changingSong(from, to); };

        QVERIFY(live.show(taken(song), 2));   // the chorus
        QVERIFY(!changes(brief, song));            // the chorus comes back before it left
        QVERIFY(!changes(brief, briefRetitled));   // it's leaving already, and not because of this step
        for (const LiveItem &item : {taken(song), inService(song)}) {
            QVERIFY(live.show(item, 2));
            QVERIFY(!changes(empty, emptyRetitled));   // the old slides stay
            QVERIFY(!changes(empty, song));
            QVERIFY(changes(empty, brief));            // the order plays again, without the chorus
        }
        // A service item takes in every saved step at once, so this step replaces an older copy.
        QVERIFY(changes(brief, briefRetitled));

        // The screen shows the old words, on the old slide.
        Song reworded = song;
        reworded.groups[1].slides[0] = "And heaven and angels sing";
        QVERIFY(live.show(taken(song), 2));
        QVERIFY(!changes(reworded, song));
        QVERIFY(!changes(song, reworded));

        // The live copy of a service item is older, and the step changes only the words of its slide.
        QVERIFY(live.show(inService(song), 2));
        QVERIFY(!changes(brief, reworded));
        // The live copy's slide has moved since, so saving the step puts another slide on screen.
        Song moved = song, movedRetitled;
        moved.groups[0].slides.move(0, 1);
        movedRetitled = moved;
        movedRetitled.title = "Joy";
        QVERIFY(live.show(inService(song), 0));
        QVERIFY(changes(moved, movedRetitled));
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
        const auto changes = [&](const QUuid &arrangement) {
            return guard.onAir().changingItemArrangement(idText(item.id), idText(arrangement), arrangementsOf(song));
        };
        QVERIFY(take(2));   // the chorus
        QVERIFY(changes(brief));
        QVERIFY(!changes(full));
        QVERIFY(!guard.onAir().changingItemArrangement(idText(QUuid::createUuid()), idText(brief), arrangementsOf(song)));
        QVERIFY(!changes(QUuid::createUuid()));   // deleted while the question was open

        // An arrangement replaces the item's Planning Center order.
        item.customSequence = {"Chorus", "Verse"};
        QVERIFY(take(0));
        QVERIFY(changes(brief));
        QVERIFY(!changes(full));

        QVERIFY(live.show(taken(song, full), 2));   // live from the library, so no item is live
        QVERIFY(!changes(brief));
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
        const QStringList verseOnly{idText(song.groups[0].id)}, both = verseOnly + QStringList{chorus};

        // The live item plays the default, and another item with this song has its own order.
        const LiveItem plain = itemWithOrder(song, {});
        QVERIFY(live.show(plain, 2));   // the chorus
        QVERIFY(!guard.onAir().changingItemOrder(another, verseOnly));
        // Another program gave the live item an order, and the live copy is older. The edit replaces the live copy.
        QVERIFY(guard.onAir().changingItemOrder(idText(plain.id()), verseOnly));
        QVERIFY(guard.onAir().removingStep(id, main, chorus, sequenceOf(song), arrangementsOf(song)));

        // The live item has its own order. Only an edit to that order counts.
        const LiveItem ordered = itemWithOrder(song, {"Chorus", "Verse"});
        QCOMPARE(ordered.arrangement, ordered.id());
        QVERIFY(live.show(ordered, 0));
        QVERIFY(guard.onAir().changingItemOrder(idText(ordered.id()), verseOnly));
        QVERIFY(!guard.onAir().changingItemOrder(idText(ordered.id()), both));
        QVERIFY(!guard.onAir().changingItemOrder(another, verseOnly));
        QVERIFY(!guard.onAir().removingStep(id, main, chorus, sequenceOf(song), arrangementsOf(song)));

        // The same for a song with no saved arrangements.
        song.arrangements.clear();
        const LiveItem only = itemWithOrder(song, {"Chorus", "Verse"});
        QVERIFY(live.show(only, 0));
        QVERIFY(guard.onAir().changingItemOrder(idText(only.id()), verseOnly));
        QVERIFY(!guard.onAir().changingItemOrder(another, verseOnly));
        QVERIFY(!guard.onAir().removingStep(id, "", chorus, sequenceOf(song), arrangementsOf(song)));
    }

    // An edit takes a live blank step off the screen only if the new order doesn't have the step (#596). The
    // question then has no words to quote (#595).
    void aBlankStepOfAnItemsOrderLeavesOnlyIfTheEditDropsIt()
    {
        LiveState live;
        AirGuard guard(&live);
        const Song song = joy();
        const LiveItem item = inService(song, {"Intro", "Verse", "Chorus"});
        const QString itemId = idText(item.id());
        const QStringList steps{idText(song.groups[1].id), idText(song.groups[0].id)};
        QVERIFY(!guard.onAir().changingItemOrder(itemId, steps));   // nothing is live
        QVERIFY(live.show(item, 0));
        QCOMPARE(live.currentText(), QString());
        QVERIFY(guard.onAir().blankStep);
        QVERIFY(guard.onAir().changingItemOrder(itemId, steps));
        QVERIFY(!guard.onAir().changingItemOrder(itemId, steps + QStringList{idText(blankStepId(item.id(), "Intro"))}));
        QVERIFY(!guard.onAir().changingItemOrder(idText(QUuid::createUuid()), steps));
        live.clearAll();
        QVERIFY(!guard.onAir().changingItemOrder(itemId, steps));

        QVERIFY(live.show(item, 1));
        QVERIFY(!guard.onAir().blankStep);
        QVERIFY(!guard.onAir().changingItemOrder(itemId, steps));
    }

    // The next lyrics show at once if the text layer isn't cleared. A blank step puts up an empty text layer, so its
    // background doesn't matter (#595).
    void aBlankStepIsOnAirWhileItsTextLayerIsUp_data()
    {
        using Change = std::function<void(LiveState &)>;
        QTest::addColumn<bool>("lowerThird");
        QTest::addColumn<bool>("fileMissing");
        QTest::addColumn<Change>("change");
        QTest::addColumn<bool>("onAir");
        const auto rows = [](const char *name, const Change &change, bool content, bool lowerThird) {
            QTest::addRow("%s", name) << false << false << change << content;
            QTest::addRow("%s, lower third", name) << true << false << change << lowerThird;
        };
        const Change none = [](LiveState &) {}, logo = [](LiveState &live) {
            live.setLogo(QUuid::createUuid());
            live.goToLogo();
        };
        rows("nothing cleared", none, true, true);
        rows("background cleared", [](LiveState &live) { live.clearBackground(); }, true, true);
        rows("background replaced", [](LiveState &live) { live.setBackground(BackgroundRef::media(kOther), {}); }, true, true);
        QTest::newRow("background file missing") << false << true << none << true;
        rows("text cleared", [](LiveState &live) { live.clearText(); }, false, true);
        rows("lower third cleared", [](LiveState &live) { live.clearLowerThird(); }, true, false);
        rows("black", [](LiveState &live) { live.goToBlack(); }, true, true);
        rows("logo", logo, true, true);
        rows("all cleared", [](LiveState &live) { live.clearAll(); }, false, false);
    }

    void aBlankStepIsOnAirWhileItsTextLayerIsUp()
    {
        QFETCH(bool, lowerThird);
        QFETCH(bool, fileMissing);
        QFETCH(std::function<void(LiveState &)>, change);
        QFETCH(bool, onAir);
        const Song song = joy();
        LiveItem item = inService(song, {"Intro", "Verse"});
        item.slides[0].background = SlideBackground{BackgroundRef::media(kPicture), {}, SlideBackground::Source::Item};
        if (lowerThird) {
            for (LiveSlide &s : item.slides)
                s.lowerThird = std::exchange(s.content, std::nullopt);
        }
        LiveState live;
        AirGuard guard(&live);
        if (fileMissing)
            live.setMediaCheck([](const QUuid &) { return MediaCheck{.status = MediaStatus::Missing, .message = "The file is missing."}; });
        QVERIFY(live.show(item, 0));
        QCOMPARE(live.backgroundAlert().isEmpty(), !fileMissing);
        change(live);
        QCOMPARE(guard.onAir().blankStep, onAir);
        QCOMPARE(guard.onAir().changingItemOrder(idText(item.id()), {idText(song.groups[0].id)}), onAir);
    }

    // A blank slide that belongs to the song, such as an "Instrumental", also shows an empty text layer. The slide
    // is on air while that layer or its background is up (#597).
    void aBlankSlideOfTheSongIsOnAirWhileItsTextOrBackgroundIsUp_data()
    {
        using Change = std::function<void(LiveState &)>;
        QTest::addColumn<bool>("lowerThird");
        QTest::addColumn<SlideBackground::Source>("source");
        QTest::addColumn<bool>("fileMissing");
        QTest::addColumn<Change>("change");
        QTest::addColumn<bool>("onAir");
        using Source = SlideBackground::Source;
        const auto rows = [](const char *name, const Change &change, bool onAir) {
            QTest::addRow("%s", name) << false << Source::Song << false << change << onAir;
            QTest::addRow("%s, lower third", name) << true << Source::Song << false << change << onAir;
        };
        const Change none = [](LiveState &) {}, clearBackground = [](LiveState &live) { live.clearBackground(); };
        const Change replace = [](LiveState &live) { live.setBackground(BackgroundRef::media(kOther), {}); };
        const Change clearWords = [](LiveState &live) {
            live.clearText();
            live.clearLowerThird();
        };
        rows("nothing cleared", none, true);
        rows("background cleared", clearBackground, true);
        rows("text cleared", clearWords, true);
        rows("text and background cleared", [=](LiveState &live) { clearWords(live); clearBackground(live); }, false);
        rows("all cleared", [](LiveState &live) { live.clearAll(); }, false);
        rows("black, background cleared", [=](LiveState &live) { clearBackground(live); live.goToBlack(); }, true);
        rows("logo, background cleared", [=](LiveState &live) {
            clearBackground(live);
            live.setLogo(QUuid::createUuid());
            live.goToLogo();
        }, true);
        rows("black, all cleared", [](LiveState &live) { live.clearAll(); live.goToBlack(); }, false);
        QTest::newRow("another layer cleared") << true << Source::Song << false
            << Change([=](LiveState &live) { live.clearText(); clearBackground(live); }) << true;
        for (const auto &[name, source] : {std::pair("slide", Source::Slide), std::pair("item", Source::Item)}) {
            QTest::addRow("own background of the %s replaced", name) << false << source << false << replace << true;
            QTest::addRow("own background of the %s replaced, text cleared", name) << false << source << false
                << Change([=](LiveState &live) { replace(live); clearWords(live); }) << false;
        }
        QTest::newRow("background file missing") << false << Source::Song << true << none << true;
        QTest::newRow("background file missing, text cleared") << false << Source::Song << true << clearWords << false;
    }

    void aBlankSlideOfTheSongIsOnAirWhileItsTextOrBackgroundIsUp()
    {
        QFETCH(bool, lowerThird);
        QFETCH(SlideBackground::Source, source);
        QFETCH(bool, fileMissing);
        QFETCH(std::function<void(LiveState &)>, change);
        QFETCH(bool, onAir);
        Song song = joy();
        song.groups << Group{QUuid::createUuid(), "Instrumental", "", {""}};
        const QString id = idText(song.id), instrumental = idText(song.groups[2].id), key = instrumental + "/0";
        song.arrangements[0].sequence.prepend(song.groups[2].id);
        ServiceItem stored;
        stored.id = QUuid::createUuid();
        stored.kind = ServiceItem::Kind::Song;
        stored.ref = song.id;
        LiveItem item = liveItem(stored, song, templateSet({}), {});
        item.slides[0].background = SlideBackground{BackgroundRef::media(kPicture), {}, source};
        if (lowerThird) {
            for (LiveSlide &s : item.slides)
                s.lowerThird = std::exchange(s.content, std::nullopt);
        }
        LiveState live;
        AirGuard guard(&live);
        if (fileMissing)
            live.setMediaCheck([](const QUuid &) { return MediaCheck{.status = MediaStatus::Missing, .message = "The file is missing."}; });
        QVERIFY(live.show(item, 0));
        QCOMPARE(live.backgroundAlert().isEmpty(), !fileMissing);
        change(live);

        const OnAir on = guard.onAir();
        QVERIFY(!on.blankStep);
        const QString brief = idText(song.arrangements[1].id);   // it has no Instrumental
        QCOMPARE(on.changingItemArrangement(idText(item.id()), brief, arrangementsOf(song)), onAir);
        QCOMPARE(on.changingDefault(id, brief, arrangementsOf(song)), onAir);
        QCOMPARE(on.removing(id, key), onAir);
        QCOMPARE(on.disabling({{id, QStringList{key}}}), onAir);
        QCOMPARE(on.removingGroup(id, instrumental), onAir);
        Song undone = song;
        undone.defaultArrangement = song.arrangements[1].id;
        QCOMPARE(on.changingSong(song, undone), onAir);
    }

    // A slide of the song's own that has no lyrics can still show box text or a picture. The question must not call it
    // a blank step (#595).
    void aStoredSlideWithoutLyricsIsntABlankStep()
    {
        LiveState live;
        AirGuard guard(&live);
        Song song = joy();
        song.groups[0].slides = {"", ""};
        song.groups[0].fitSlideOverrides();
        overrides::setRegionText(song.groups[0].slideOverrides[0], "box", "Welcome");
        overrides::setBackground(song.groups[0].slideOverrides[1], BackgroundRef::media(kPicture));
        const LiveItem item = inService(song, {"Verse", "Intro"});
        for (const int slide : {0, 1}) {
            QVERIFY(live.show(item, slide));
            QCOMPARE(guard.onAir().name, song.title);
            QVERIFY(!guard.onAir().blankStep);
        }
        QVERIFY(live.show(item, 2));   // the order's Intro
        QVERIFY(guard.onAir().blankStep);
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

    // A media item is on air while its own file is up (#622), and also under a cover.
    void aMediaItemIsOnAirWhileItsFileIsUp()
    {
        LiveState live;
        AirGuard guard(&live);
        QSignalSpy changed(&guard, &AirGuard::changed);
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Media;
        item.ref = kPicture;
        QCOMPARE(guard.mediaItem(), QString());
        QVERIFY(live.show(liveItem(item, std::nullopt, templateSet({}), {}), 0));
        QCOMPARE(guard.mediaItem(), idText(item.id));
        QCOMPARE(changed.count(), 1);
        live.goToBlack();
        QCOMPARE(guard.mediaItem(), idText(item.id));
        live.goToBlack();
        QVERIFY(live.setBackground(BackgroundRef::media(kOther), {}));   // another file replaces it
        QCOMPARE(guard.mediaItem(), QString());
        QVERIFY(live.setBackground(BackgroundRef::media(kPicture), {}));
        QCOMPARE(guard.mediaItem(), idText(item.id));
        live.clearBackground();
        QCOMPARE(guard.mediaItem(), QString());
        QVERIFY(live.show(inService(joy()), 0));
        QCOMPARE(guard.mediaItem(), QString());
    }
};

QTEST_MAIN(AirGuardTest)
#include "tst_airguard.moc"

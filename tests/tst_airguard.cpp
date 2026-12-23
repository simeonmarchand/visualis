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
        const QString id = idText(song.id), verse = idText(song.groups[0].id), chorus = idText(song.groups[1].id);
        const QString main = idText(song.arrangements[0].id), brief = idText(song.arrangements[1].id);
        QVERIFY(live.show(taken(song), 0));
        QVERIFY(!guard.onAir().removingStep(id, main, verse));   // it plays twice
        QVERIFY(live.show(taken(song), 2));   // the chorus
        QVERIFY(guard.onAir().removingStep(id, main, chorus));
        QVERIFY(!guard.onAir().removingStep(id, main, verse));
        QVERIFY(!guard.onAir().removingStep(id, brief, chorus));
        QVERIFY(live.show(taken(song, song.arrangements[1].id), 0));
        QVERIFY(guard.onAir().removingStep(id, brief, verse));

        // The same goes for the song's default, and for a live item whose own arrangement was deleted.
        song.defaultArrangement = song.arrangements[1].id;
        QVERIFY(live.show(taken(song), 0));
        QVERIFY(guard.onAir().removingStep(id, brief, verse));
        QVERIFY(!guard.onAir().removingStep(id, main, verse));
        QVERIFY(live.show(taken(song, QUuid::createUuid()), 0));
        QVERIFY(guard.onAir().removingStep(id, brief, verse));

        // With no arrangement, the groups play in order. The editor makes an arrangement for its first change.
        song.arrangements.clear();
        QVERIFY(live.show(taken(song), 2));
        QVERIFY(guard.onAir().removingStep(id, "", chorus));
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

        // The live item plays the default, and another item with this song has its own order.
        const LiveItem plain = itemWithOrder(song, {});
        QVERIFY(live.show(plain, 2));   // the chorus
        QVERIFY(!guard.onAir().removingStep(id, another, chorus));
        QVERIFY(guard.onAir().removingStep(id, main, chorus));

        // The live item has its own order. Only an edit to that order counts.
        const LiveItem ordered = itemWithOrder(song, {"Chorus", "Verse"});
        QCOMPARE(ordered.arrangement, ordered.id());
        QVERIFY(live.show(ordered, 0));
        QVERIFY(guard.onAir().removingStep(id, idText(ordered.id()), chorus));
        QVERIFY(!guard.onAir().removingStep(id, another, chorus));
        QVERIFY(!guard.onAir().removingStep(id, main, chorus));

        // The same for a song with no saved arrangements.
        song.arrangements.clear();
        const LiveItem only = itemWithOrder(song, {"Chorus", "Verse"});
        QVERIFY(live.show(only, 0));
        QVERIFY(guard.onAir().removingStep(id, idText(only.id()), chorus));
        QVERIFY(!guard.onAir().removingStep(id, another, chorus));
        QVERIFY(!guard.onAir().removingStep(id, "", chorus));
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

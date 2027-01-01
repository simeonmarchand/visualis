#include "live/commands.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/slidechange.h"
#include "template/overrides.h"
#include "template/templatejson.h"

#include <QJsonValue>
#include <QSet>
#include <QSignalSpy>
#include <QTimeZone>
#include <QtTest>

using namespace visualis;

namespace {

// A song taken live from the library, through the built-in template.
LiveItem libraryItem(const Song &song, const QUuid &arrangement = {})
{
    return liveSong(song, arrangement, templateSet({}), {});
}

// Intro (blank), a two-slide verse, and a chorus the arrangement repeats:
// slides are "", V1a, V1b, C, C.
Song sample()
{
    Song s;
    s.title = "Joy to the World";   // public domain
    s.groups = {
        Group{QUuid::createUuid(), "Intro", "#b3a624", {""}},
        Group{QUuid::createUuid(), "Verse 1", "#0078cc", {"Joy to the world", "Let earth receive her King"}},
        Group{QUuid::createUuid(), "Chorus", "#cc004f", {"And heaven and nature sing"}},
    };
    const auto &g = s.groups;
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {g[0].id, g[1].id, g[2].id, g[2].id}, {}}};
    return s;
}

// Verse 1 (2 slides), Chorus, Verse 2, Bridge, and a Tag the arrangement doesn't use,
// arranged V1 C V2 C B C. Slides: 0 V1a, 1 V1b, 2 C, 3 V2, 4 C, 5 B, 6 C.
Song arranged()
{
    Song s;
    s.title = "Arranged";
    s.groups = {
        Group{QUuid::createUuid(), "Verse 1", "", {"v1a", "v1b"}},
        Group{QUuid::createUuid(), "Chorus", "", {"c"}},
        Group{QUuid::createUuid(), "Verse 2", "", {"v2"}},
        Group{QUuid::createUuid(), "Bridge", "", {"b"}},
        Group{QUuid::createUuid(), "Tag", "", {"t"}},
    };
    const auto &g = s.groups;
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default",
                                  {g[0].id, g[1].id, g[2].id, g[1].id, g[3].id, g[1].id}, {}}};
    return s;
}

ServiceItem songItem(const Song &song)
{
    return ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Song, song.title, song.id, {}, {}, {}, {}, {}, {}, {}};
}

ServiceItem header(const QString &title)
{
    return ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Header, title, {}, {}, {}, {}, {}, {}, {}, {}};
}

ServiceItem textItem(const QString &title, const QString &body)
{
    return ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Text, title, {}, {}, {}, body, {}, {}, {}, {}};
}

// A header, sample() (5 slides), a placeholder, arranged() (7 slides), a text slide:
// service items 0..4, with slides only at 1, 3, and 4.
QList<LiveItem> service()
{
    Song a = sample();
    a.id = QUuid::createUuid();
    Song b = arranged();
    b.id = QUuid::createUuid();
    ServiceItem missing = songItem(b);
    missing.kind = ServiceItem::Kind::Placeholder;
    return {liveItem(header("Worship"), std::nullopt, templateSet({}), {}), liveItem(songItem(a), a, templateSet({}), {}), liveItem(missing, std::nullopt, templateSet({}), {}),
            liveItem(songItem(b), b, templateSet({}), {}), liveItem(textItem("Welcome", "Welcome!"), std::nullopt, templateSet({}), {})};
}

// service(), already open, with a clock that the test sets. Planning Center's planned lengths are
// 5:00 for the first song and 2:00 for the text slide.
struct TimedService {
    TimedService()
    {
        setPlanned(1, 300);
        setPlanned(4, 120);
        live.setClock([this] { return now; });
        live.setService(id, items, {});
    }
    void setPlanned(int item, int seconds) { items[item].source->importSnapshot["lengthSeconds"] = seconds; }
    QString textAfter(int seconds)
    {
        now = now.addSecs(seconds);
        return live.itemTiming().text(now);
    }

    QDateTime now{QDate(2026, 12, 20), QTime(10, 0), QTimeZone::UTC};
    QUuid id = QUuid::createUuid();
    QList<LiveItem> items = service();
    LiveState live;
};

// One group of `slides` slides, played `steps` times: structurally small, huge expanded.
Song repeated(int slides, int steps)
{
    Song s;
    s.title = "Huge";
    QStringList text;
    for (int i = 0; i < slides; ++i)
        text << QString::number(i);
    s.groups = {Group{QUuid::createUuid(), "Verse", "", text}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", QList<QUuid>(steps, s.groups[0].id), {}}};
    return s;
}

// A media check that knows the given assets, the rest missing, and counts its calls.
struct FakeMedia {
    QSet<QUuid> present;
    std::shared_ptr<int> calls = std::make_shared<int>(0);
    MediaCheckFn fn() const
    {
        return [present = present, calls = calls](const QUuid &id) {
            ++*calls;
            MediaCheck c;
            c.status = present.contains(id) ? MediaStatus::Ok : MediaStatus::Missing;
            c.path = present.contains(id) ? QStringLiteral("/media/still.jpg") : QString();
            c.message = present.contains(id) ? QString() : QStringLiteral("\"Sunrise.jpg\" is missing from the media folder.");
            return c;
        };
    }
};

const Transition kFade{TransitionKind::Fade, 800};

// A scripture item with one slide for each of `passages`, which are StyledText (#639).
LiveItem reading(const QStringList &passages)
{
    Song s;
    s.title = "Acts 2";
    for (const QString &passage : passages) {
        Group g{QUuid::createUuid(), "Acts 2", {}, {"Plain words"}};
        g.regionText = {{"main", passage}, {"reference", "Acts 2"}, {"attribution", "KJV"}};
        s.groups << g;
    }
    const ServiceItem item{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Scripture, .title = s.title};
    return liveItem(item, s, templateSet({}), {});
}

// #99: a media item, through the built-in template (its background transition is a cut).
LiveItem mediaItem(const QUuid &asset, const QString &title = QStringLiteral("Countdown"))
{
    ServiceItem item{QUuid::createUuid(), ServiceItem::Kind::Media, title, asset, {}, {}, {}, {}, {}, {}, {}};
    return liveItem(item, std::nullopt, templateSet({}), {});
}

// sample() with its own background, as a service item.
LiveItem songWithBackground(const QUuid &asset)
{
    Song song = sample();
    song.id = QUuid::createUuid();
    song.defaultBackground = BackgroundRef::media(asset);
    return liveItem(songItem(song), song, templateSet({}), {});
}

LiveItem songItemOf(Song song)
{
    song.id = QUuid::createUuid();
    return liveItem(songItem(song), song, templateSet({}), {});
}

} // namespace

class LiveStateTest : public QObject
{
    Q_OBJECT

private slots:
    void startsWithNothingLive()
    {
        LiveState live;
        QVERIFY(!live.hasSlide());
        QCOMPARE(live.slideIndex(), -1);
        QVERIFY(live.currentText().isEmpty());
        QVERIFY(!live.next());
        QVERIFY(!live.previous());
        QVERIFY(!live.goToSlide(0));
    }

    // #93: the outputs bind to the live slide's content layer.
    void contentFollowsTheLiveSlide()
    {
        LiveState live;
        QCOMPARE(live.content(), Content());
        const LiveItem item = libraryItem(sample());
        QVERIFY(live.show(item, 1));
        QCOMPARE(live.content(), *item.slides[1].content);
        QCOMPARE(live.content().regions["main"].text, QStringLiteral("Joy to the world"));
        live.next();
        QCOMPARE(live.content(), *item.slides[2].content);
        live.clearText();   // each output decides what clearing hides, as with currentText
        QCOMPARE(live.content(), *item.slides[2].content);
    }

    // #93: after the live song or its template changes, what's live is the new rendering, at
    // the same slide.
    void updateSwapsInANewRenderingAtTheSameSlide()
    {
        LiveState live;
        Song song = sample();
        song.id = QUuid::createUuid();
        live.show(libraryItem(song), 3);
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.regions[0].style.fontFamily = "Georgia";
        song.defaultTemplate = t.id;
        QSignalSpy spy(&live, &LiveState::changed);
        QVERIFY(live.update(liveSong(song, {}, templateSet({t}), {})));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(live.slideIndex(), 3);
        QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Georgia"));

        song.groups.removeLast();   // the chorus: 5 slides become 3
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 2);   // clamped to the last one it has now
        QCOMPARE(live.slideCount(), 3);

        Song other = sample();
        other.id = QUuid::createUuid();
        QVERIFY(!live.update(libraryItem(other)));   // not what's live: nothing changes
        QCOMPARE(live.songId(), song.id.toString(QUuid::WithoutBraces));
    }

    // A slide added to a repeated group keeps the same repeat live, not an earlier one (#539).
    void aSlideAddedToARepeatedGroupKeepsTheLiveRepeat()
    {
        LiveState live;
        Song song = repeated(1, 3);   // Tag Tag Tag
        song.id = QUuid::createUuid();
        live.show(libraryItem(song), 2);   // the third Tag
        song.groups[0].slides << "added";   // Tag/0 Tag/1 Tag/0 Tag/1 Tag/0 Tag/1
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 4);
        QCOMPARE(live.currentSlide()->step, 2);
    }

    // A slide added to another group between the repeats doesn't move the live slide either (#539).
    void aSlideAddedBetweenRepeatsKeepsTheLiveRepeat()
    {
        LiveState live;
        Song song;
        song.id = QUuid::createUuid();
        song.groups = {Group{QUuid::createUuid(), "Chorus", "", {"c"}}, Group{QUuid::createUuid(), "X", "", {"x"}}};
        const QUuid c = song.groups[0].id, x = song.groups[1].id;
        song.arrangements = {Arrangement{QUuid::createUuid(), "Default", {c, x, c, x, c}, {}}};
        live.show(libraryItem(song), 4);   // the third Chorus
        song.groups[1].slides << "x2";      // C X X C X X C
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 6);
        QCOMPARE(live.currentSlide()->step, 4);
    }

    // With no repeat, a slide added before the live slide shifts the live slide forward by one.
    void aSlideAddedBeforeAnUnrepeatedLiveSlideFollowsIt()
    {
        LiveState live;
        Song song = arranged();   // 0 V1a, 1 V1b, 2 C, 3 V2, 4 C, 5 B, 6 C
        song.id = QUuid::createUuid();
        live.show(libraryItem(song), 3);   // Verse 2
        song.groups[0].slides << "v1c";
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 4);
        QCOMPARE(live.currentText(), QStringLiteral("v2"));
    }

    // A slide deleted from a repeated group keeps the same repeat live.
    void aSlideDeletedFromARepeatedGroupKeepsTheLiveRepeat()
    {
        LiveState live;
        Song song = repeated(3, 3);   // 0 1 2 0 1 2 0 1 2
        song.id = QUuid::createUuid();
        live.show(libraryItem(song), 6);   // the third repeat's first slide
        song.groups[0].slides.removeAt(1);   // 0 2 0 2 0 2
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 4);
        QCOMPARE(live.currentSlide()->step, 2);
    }

    // When the live slide itself is deleted, live stays in the same repeat of its group, on
    // that repeat's last slide, so Next doesn't skip ahead.
    void deletingTheLiveSlideKeepsItsRepeat()
    {
        LiveState live;
        Song song = arranged();
        song.id = QUuid::createUuid();
        song.groups[1].slides = {"c1", "c2"};
        song.arrangements[0].sequence << song.groups[1].id;   // V1 C V2 C B C C
        // 0 V1a, 1 V1b, 2 c1, 3 c2, 4 V2, 5 c1, 6 c2, 7 B, 8 c1, 9 c2, 10 c1, 11 c2
        live.show(libraryItem(song), 6);   // the second Chorus's c2
        song.groups[1].slides.removeLast();   // 0 V1a, 1 V1b, 2 c1, 3 V2, 4 c1, 5 B, 6 c1, 7 c1
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 4);
        QCOMPARE(live.currentSlide()->step, 3);
        QVERIFY(live.next());
        QCOMPARE(live.currentText(), QStringLiteral("b"));
    }

    // A disabled live slide hands live to the next slide in the same repeat.
    void disablingTheLiveSlideTakesTheNextInItsRepeat()
    {
        LiveState live;
        Song song = repeated(3, 3);   // 0 1 2 0 1 2 0 1 2
        song.id = QUuid::createUuid();
        live.show(libraryItem(song), 4);   // the second repeat's "1"
        song.groups[0].fitSlideOverrides();
        song.groups[0].slideOverrides[1]["enabled"] = false;   // 0 2 0 2 0 2
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 3);
        QCOMPARE(live.currentText(), QStringLiteral("2"));
    }

    // Disabling the live slide of a one-slide group removes the group: the slide that took its
    // place goes live, not a later section.
    void disablingTheLiveOneSlideGroupTakesTheSlideAfterIt()
    {
        LiveState live;
        Song song = arranged();
        song.id = QUuid::createUuid();
        song.arrangements[0].sequence << song.groups[4].id;   // V1 C V2 C B C T
        // 0 V1a, 1 V1b, 2 c, 3 V2, 4 c, 5 B, 6 c, 7 t
        live.show(libraryItem(song), 4);   // the second Chorus
        song.groups[1].fitSlideOverrides();
        song.groups[1].slideOverrides[0]["enabled"] = false;   // 0 V1a, 1 V1b, 2 V2, 3 B, 4 t
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 3);
        QCOMPARE(live.currentText(), QStringLiteral("b"));
    }

    // A relink to a different song keeps the live index, even when the Planning Center sequence
    // gives both songs the same blank Intro group.
    void relinkingAPlanningCenterItemKeepsTheLiveIndex()
    {
        LiveState live;
        Song a;
        a.id = QUuid::createUuid();
        a.title = "A";
        a.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"v1"}}, Group{QUuid::createUuid(), "Chorus", "", {"c1", "c2"}},
                    Group{QUuid::createUuid(), "Verse 2", "", {"v2"}}, Group{QUuid::createUuid(), "Bridge", "", {"b"}}};
        ServiceItem item = songItem(a);
        item.customSequence = {"Intro", "Verse 1", "Chorus", "Verse 2", "Chorus", "Bridge", "Chorus"};
        // 0 Intro, 1 v1, 2 c1, 3 c2, 4 v2, 5 c1, 6 c2, 7 b, 8 c1, 9 c2
        live.show(liveItem(item, a, templateSet({}), {}), 8);   // the third Chorus

        Song b = a;   // the same layout, with its own ids
        b.id = QUuid::createUuid();
        b.title = "B";
        for (Group &g : b.groups)
            g.id = QUuid::createUuid();
        item.ref = b.id;
        QVERIFY(live.update(liveItem(item, b, templateSet({}), {})));
        QCOMPARE(live.slideIndex(), 8);
        QCOMPARE(live.currentText(), QStringLiteral("c1"));
    }

    // An arrangement edit that adds or removes a repeat makes the nearest repeat live, and the
    // later one on a tie.
    void anArrangementEditThatChangesTheRepeatsTakesTheNearest()
    {
        LiveState live;
        Song song = arranged();   // 0 V1a, 1 V1b, 2 C, 3 V2, 4 C, 5 B, 6 C
        song.id = QUuid::createUuid();
        const QUuid chorus = song.groups[1].id;
        live.show(libraryItem(song), 4);   // the second Chorus
        song.arrangements[0].sequence.prepend(chorus);   // 0 C, 1 V1a, 2 V1b, 3 C, 4 V2, 5 C, 6 B, 7 C
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 5);   // 3 and 5 are as near: the forward one

        live.goToSlide(7);   // the last Chorus
        song.arrangements[0].sequence.removeFirst();
        song.arrangements[0].sequence.removeAt(1);   // V1 V2 C B C: 0 V1a, 1 V1b, 2 V2, 3 C, 4 B, 5 C
        QVERIFY(live.update(libraryItem(song)));
        QCOMPARE(live.slideIndex(), 5);
    }

    void showTakesASongLive()
    {
        LiveState live;
        QSignalSpy spy(&live, &LiveState::changed);
        QVERIFY(live.show(libraryItem(sample()), 1));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(live.songTitle(), QStringLiteral("Joy to the World"));
        QCOMPARE(live.slideCount(), 5);
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.currentText(), QStringLiteral("Joy to the world"));
        QCOMPARE(live.nextText(), QStringLiteral("Let earth receive her King"));
        QCOMPARE(live.groupLabel(), QStringLiteral("Verse 1"));
        QCOMPARE(live.groupColor(), QStringLiteral("#0078cc"));
    }

    void goToGroupJumpsToTheNextOneAhead()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 3);   // Verse 2
        QVERIFY(live.goToGroupWithHotKey("c"));
        QCOMPARE(live.slideIndex(), 4);   // the Chorus after Verse 2, not the first one
        QVERIFY(live.goToGroupWithHotKey("C"));
        QCOMPARE(live.slideIndex(), 6);
        QVERIFY(live.goToGroupWithHotKey("c"));   // none ahead: wraps to the first
        QCOMPARE(live.slideIndex(), 2);
    }

    void goToGroupStepsThroughGroupsWithTheSameLetter()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 0);
        QVERIFY(live.goToGroupWithHotKey("v"));
        QCOMPARE(live.groupLabel(), QStringLiteral("Verse 2"));
        QVERIFY(live.goToGroupWithHotKey("v"));
        QCOMPARE(live.groupLabel(), QStringLiteral("Verse 1"));
        QCOMPARE(live.slideIndex(), 0);   // its first slide
    }

    void goToGroupFromTheMiddleOfAGroupGoesToTheNextStart()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 1);   // second slide of Verse 1
        QVERIFY(live.goToGroupWithHotKey("b"));
        QCOMPARE(live.slideIndex(), 5);
    }

    // A slide's hot key (#532) names the slide by song and slide key. Repeats of a group share the
    // key, so each press goes to the next repeat, as a group's hot key does.
    void aSongSlideKeyStepsThroughItsRepeats()
    {
        Song song = arranged();
        song.id = QUuid::createUuid();
        const SongSlideRef chorus{song.id, song.groups[1].id, 0};
        LiveState live;
        live.show(libraryItem(song), 3);   // Verse 2
        QVERIFY(live.goToSongSlide(chorus));
        QCOMPARE(live.slideIndex(), 4);
        QVERIFY(live.goToSongSlide(chorus));
        QCOMPARE(live.slideIndex(), 6);
        QVERIFY(live.goToSongSlide(chorus));   // none ahead: wraps to the first
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(live.goToSongSlide({song.id, song.groups[0].id, 1}));
        QCOMPARE(live.slideIndex(), 1);
        // A slide that occurs once is taken live again, which brings back cleared text.
        live.clearText();
        QVERIFY(live.goToSongSlide({song.id, song.groups[0].id, 1}));
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(!live.textCleared());
    }

    // Outside the live song, the slide comes from the first item of the service being run that has
    // it, searching after the live item and wrapping to the start. The live song is searched first,
    // so a song sung twice stays in the item being sung.
    void aSongSlideKeyFindsTheSongInTheService()
    {
        Song a = sample();
        a.id = QUuid::createUuid();
        Song b = arranged();
        b.id = QUuid::createUuid();
        LiveState live;
        live.setService(QUuid::createUuid(), {liveItem(songItem(a), a, templateSet({}), {}),
                                              liveItem(songItem(b), b, templateSet({}), {}),
                                              liveItem(songItem(a), a, templateSet({}), {})});
        QVERIFY(live.goToSongSlide({b.id, b.groups[3].id, 0}));   // nothing live: Bridge
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 5);
        QVERIFY(live.goToSongSlide({a.id, a.groups[2].id, 0}));   // after item 1: item 2's Chorus
        QCOMPARE(live.itemIndex(), 2);
        QCOMPARE(live.slideIndex(), 3);
        QVERIFY(live.goToSongSlide({a.id, a.groups[1].id, 0}));   // stays in the live item
        QCOMPARE(live.itemIndex(), 2);
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(live.goToSongSlide({b.id, b.groups[0].id, 1}));   // wraps to item 1
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 1);
    }

    // A song that isn't live or in the service being run, or a slide it doesn't have, changes
    // nothing. The key never takes a song live from the library.
    void aSongSlideKeyWithNowhereToGoDoesNothing()
    {
        Song song = arranged();
        song.id = QUuid::createUuid();
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QVERIFY(live.goToItem(1));
        QSignalSpy spy(&live, &LiveState::changed);
        QVERIFY(!live.goToSongSlide({song.id, song.groups[1].id, 0}));
        const LiveItem &first = live.serviceItems()[1];
        QVERIFY(!live.goToSongSlide({first.song.id, QUuid::createUuid(), 0}));
        QVERIFY(!live.goToSongSlide({first.song.id, first.song.groups[1].id, 7}));
        QVERIFY(!live.goToSongSlide({}));
        QCOMPARE(spy.count(), 0);
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 0);
    }

    void goToGroupNotInTheArrangementDoesNothing()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 2);
        QSignalSpy spy(&live, &LiveState::changed);
        QVERIFY(!live.goToGroupWithHotKey("t"));   // Tag isn't arranged
        QVERIFY(!live.goToGroupWithHotKey("x"));
        QVERIFY(!live.goToGroupWithHotKey(""));
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(spy.count(), 0);
    }

    // The church's group list assigns the letters (#429). Two groups can share a letter, and
    // a group's first letter doesn't reach it when the list gives it no key.
    void goToGroupUsesTheGroupListsHotKeys()
    {
        LiveState live;
        live.setGroupList({{"Verse", "", "A"}, {"Chorus", "", "A"}, {"Bridge", "", ""}});
        live.show(libraryItem(arranged()), 0);   // Verse 1
        QVERIFY(live.goToGroupWithHotKey("a"));
        QCOMPARE(live.groupLabel(), QStringLiteral("Chorus"));
        QVERIFY(live.goToGroupWithHotKey("a"));
        QCOMPARE(live.groupLabel(), QStringLiteral("Verse 2"));
        QVERIFY(!live.goToGroupWithHotKey("v"));
        QVERIFY(!live.goToGroupWithHotKey("b"));
    }

    void goToGroupBringsBackClearedText()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 0);
        live.clearText();
        QVERIFY(live.goToGroupWithHotKey("c"));
        QVERIFY(!live.textCleared());
    }

    void showBackgroundUndoesClearBackground()
    {
        LiveState live;
        live.clearAll();
        live.showBackground();
        QVERIFY(!live.backgroundCleared());
        QVERIFY(live.textCleared());   // only the background layer
    }

    // #360. Go to black covers the audience output. A second press or the next slide undoes it.
    void goToBlackTogglesAndTheNextSlideUndoesIt()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 0);
        QCOMPARE(live.cover(), LiveState::Cover::None);
        QSignalSpy changed(&live, &LiveState::changed);
        QVERIFY(live.goToBlack());
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QCOMPARE(changed.count(), 1);
        QVERIFY(live.goToBlack());   // a second press
        QCOMPARE(live.cover(), LiveState::Cover::None);

        live.goToBlack();
        QVERIFY(live.next());
        QCOMPARE(live.cover(), LiveState::Cover::None);
        QCOMPARE(live.slideIndex(), 1);
    }

    void everySlideTakeUncovers()
    {
        const Song song = arranged();
        LiveState live;
        live.setService(QUuid::createUuid(), {liveItem(songItem(song), song, templateSet({}), {})});
        const QList<std::pair<const char *, std::function<bool()>>> takes{
            {"previous", [&] { return live.previous(); }},
            {"the current slide again", [&] { return live.goToSlide(live.slideIndex()); }},
            {"a group", [&] { return live.goToGroupWithHotKey("c"); }},
            {"a service item", [&] { return live.goToItem(0, 3); }},
            {"a library song", [&] { return live.show(libraryItem(sample()), 0); }},
            {"a restore", [&] { return live.restore(libraryItem(sample()), 1, false); }},
        };
        live.goToItem(0, 2);
        for (const auto &[what, take] : takes) {
            live.goToBlack();
            QVERIFY2(take(), what);
            QVERIFY2(live.cover() == LiveState::Cover::None, what);
        }
    }

    // A test pattern (#426) ends when a slide goes live. Each way to take a slide live must send the
    // signal once, after changed().
    void everySlideTakeIsReported()
    {
        const Song song = arranged();
        const QList<LiveItem> items{liveItem(songItem(song), song, templateSet({}), {})};
        LiveState live;
        live.setService(QUuid::createUuid(), items);
        const QList<std::pair<const char *, std::function<bool()>>> takes{
            {"next, starting the service", [&] { return live.next(); }},
            {"next", [&] { return live.next(); }},
            {"previous", [&] { return live.previous(); }},
            {"the current slide again", [&] { return live.goToSlide(live.slideIndex()); }},
            {"a group", [&] { return live.goToGroupWithHotKey("c"); }},
            {"a service item", [&] { return live.goToItem(0, 3); }},
            {"another service's item", [&] { return live.goToServiceItem(QUuid::createUuid(), items, {}, 0, 1); }},
            {"a library song", [&] { return live.show(libraryItem(sample()), 0); }},
        };
        for (const auto &[what, take] : takes) {
            QStringList order;
            const auto changed = connect(&live, &LiveState::changed, this, [&order] { order << "changed"; });
            const auto went = connect(&live, &LiveState::slideWentLive, this, [&order] { order << "went live"; });
            QVERIFY2(take(), what);
            QVERIFY2(order == QStringList({"changed", "went live"}), what);
            disconnect(changed);
            disconnect(went);
        }
    }

    void onlySlideTakesAreReported()
    {
        Song song = arranged();
        song.id = QUuid::createUuid();
        LiveState live;
        QVERIFY(live.restore(libraryItem(song), 5, false));
        QSignalSpy went(&live, &LiveState::slideWentLive);
        live.setLogo(QUuid::createUuid());
        live.goToBlack();
        live.goToLogo();
        live.clearText();
        live.clearAll();
        live.pickBackground("#112233");
        live.showBackground();
        QVERIFY(live.update(libraryItem(song)));
        live.setService(QUuid::createUuid(), {liveItem(songItem(song), song, templateSet({}), {})});
        QVERIFY(live.restore(libraryItem(song), 6, false));
        QVERIFY(!live.next());                              // already at the end
        QVERIFY(!live.show(libraryItem(sample()), 99));     // live, but with no slide showing
        QCOMPARE(went.count(), 0);
    }

    // Clear All ends a test pattern (#426) even when nothing is live. No other command that takes
    // something off the screen ends it.
    void onlyClearAllIsReportedAsClearAll()
    {
        LiveState live;
        QSignalSpy cleared(&live, &LiveState::allCleared);
        live.show(libraryItem(arranged()), 0);
        live.setLogo(QUuid::createUuid());
        for (const char *command : {"clear_text", "clear_lower_third", "clear_background", "black", "logo"})
            QVERIFY2(runCommand(live, command), command);
        QCOMPARE(cleared.count(), 0);
        QVERIFY(runCommand(live, "clear_all"));
        QCOMPARE(cleared.count(), 1);
        QSignalSpy changed(&live, &LiveState::changed);
        QVERIFY(runCommand(live, "clear_all"));
        QCOMPARE(cleared.count(), 2);
        QCOMPARE(changed.count(), 0);
    }

    // Clear All is the panic key. Nothing shows after it, with or without a cover.
    void clearAllUncoversButTheOtherClearsDont()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 0);
        live.goToBlack();
        live.clearText();
        live.clearBackground();
        live.showBackground();
        live.pickBackground(QUuid::createUuid().toString());
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        live.clearAll();
        QCOMPARE(live.cover(), LiveState::Cover::None);
        QVERIFY(live.textCleared() && live.backgroundCleared());
    }

    // An edit to the live song re-renders it in place. That isn't a slide take.
    void anUpdateKeepsTheCover()
    {
        LiveState live;
        Song s = arranged();
        s.id = QUuid::createUuid();
        live.show(libraryItem(s), 1);
        live.goToBlack();
        s.groups[0].slides[1] = "edited";
        QVERIFY(live.update(libraryItem(s)));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
    }

    void goToLogoShowsTheChurchLogo()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 0);
        QVERIFY(!live.goToLogo());   // no logo set: nothing to show
        QCOMPARE(live.cover(), LiveState::Cover::None);

        const QUuid logo = QUuid::createUuid();
        live.setLogo(logo);
        QCOMPARE(live.logoId(), logo.toString(QUuid::WithoutBraces));
        QVERIFY(live.goToLogo());
        QCOMPARE(live.cover(), LiveState::Cover::Logo);
        QVERIFY(live.goToBlack());   // black from the logo, and back
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QVERIFY(live.goToLogo());
        QCOMPARE(live.cover(), LiveState::Cover::Logo);
        QVERIFY(live.goToLogo());    // a second press
        QCOMPARE(live.cover(), LiveState::Cover::None);

        live.goToLogo();
        QVERIFY(live.next());
        QCOMPARE(live.cover(), LiveState::Cover::None);
    }

    // The operator pressed Logo to take the slide off screen. When the logo's file is gone, the
    // cover still goes up and shows black, and the alert says why, before any press too. A second
    // press takes it down as usual.
    void aMissingLogoCoversWithBlackAndSaysSo()
    {
        LiveState live;
        bool missing = true;
        live.setMediaCheck([&missing](const QUuid &) {
            MediaCheck c;
            c.status = missing ? MediaStatus::Missing : MediaStatus::Ok;
            c.message = missing ? "Logo.png is missing" : "";
            c.path = missing ? "" : "/media/ab/abcdef.png";
            return c;
        });
        live.show(libraryItem(arranged()), 0);
        live.setLogo(QUuid::createUuid());
        QCOMPARE(live.logoAlert(), QStringLiteral("Logo.png is missing"));   // warned before the press
        QVERIFY(live.goToLogo());
        QCOMPARE(live.cover(), LiveState::Cover::Logo);
        QVERIFY(live.logoSource().isEmpty());   // so the cover shows black
        QVERIFY(live.goToLogo());   // a second press
        QCOMPARE(live.cover(), LiveState::Cover::None);

        // The file is back: the media library's snapshot changed.
        missing = false;
        QSignalSpy changed(&live, &LiveState::changed);
        live.recheckLogo();
        QCOMPARE(changed.count(), 1);
        QVERIFY(live.logoAlert().isEmpty());
        QCOMPARE(live.logoSource(), QUrl::fromLocalFile("/media/ab/abcdef.png"));
        live.recheckLogo();
        QCOMPARE(changed.count(), 1);   // nothing new
    }

    // The outputs can load the logo before the first press, so going to it is a cut.
    void theLogosFileIsKnownBeforeThePress()
    {
        LiveState live;
        live.setMediaCheck([](const QUuid &) {
            MediaCheck c;
            c.status = MediaStatus::Ok;
            c.path = "/media/ab/abcdef.png";
            return c;
        });
        live.setLogo(QUuid::createUuid());
        QCOMPARE(live.logoSource(), QUrl::fromLocalFile("/media/ab/abcdef.png"));
        live.setLogo({});
        QVERIFY(live.logoSource().isEmpty());
    }

    // #360: a restore after a crash puts the cover back, so the hidden slide never flashes up.
    void restorePutsTheCoverBack()
    {
        LiveState live;
        QVERIFY(live.restore(libraryItem(arranged()), 2, false, {}, {}, std::nullopt, {}, LiveState::Cover::Black));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QCOMPARE(live.slideIndex(), 2);

        live.setMediaCheck([](const QUuid &) {
            MediaCheck c;
            c.status = MediaStatus::Missing;
            c.message = "Logo.png is missing";
            return c;
        });
        live.setLogo(QUuid::createUuid());
        QVERIFY(live.restore(libraryItem(arranged()), 1, false, {}, {}, std::nullopt, {}, LiveState::Cover::Logo));
        QCOMPARE(live.cover(), LiveState::Cover::Logo);   // drawn black: its file is missing
        QVERIFY(live.logoSource().isEmpty());
        QVERIFY(!live.logoAlert().isEmpty());

        // With no logo any more, black: a Logo cover with nothing to press would be stuck.
        live.setLogo({});
        QVERIFY(live.restore(libraryItem(arranged()), 1, false, {}, {}, std::nullopt, {}, LiveState::Cover::Logo));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
    }

    // Removing the logo while it's up never shows the slide underneath.
    void removingTheLogoWhileItsUpGoesToBlack()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 0);
        live.setLogo(QUuid::createUuid());
        live.goToLogo();
        QSignalSpy changed(&live, &LiveState::changed);
        live.setLogo({});
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QVERIFY(live.logoId().isEmpty());
        QCOMPARE(changed.count(), 1);
    }

    void commandsRunByName()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 0);
        QVERIFY(runCommand(live, "next_slide"));
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(runCommand(live, "prev_slide"));
        QVERIFY(runCommand(live, "goto_slide", 5));
        QCOMPARE(live.slideIndex(), 5);
        QVERIFY(runCommand(live, "goto_group", "Chorus"));   // only the first letter counts
        QCOMPARE(live.slideIndex(), 6);
        QVERIFY(runCommand(live, "clear_text"));
        QVERIFY(live.textCleared());
        QVERIFY(runCommand(live, "clear_background"));
        QVERIFY(live.backgroundCleared());
        QVERIFY(runCommand(live, "show_background"));
        QVERIFY(!live.backgroundCleared());
        QVERIFY(runCommand(live, "clear_all"));
        QVERIFY(live.textCleared() && live.backgroundCleared());
        QVERIFY(runCommand(live, "black"));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QVERIFY(!runCommand(live, "logo"));   // no logo set
        live.setLogo(QUuid::createUuid());
        QVERIFY(runCommand(live, "logo"));
        QCOMPARE(live.cover(), LiveState::Cover::Logo);
    }

    void badCommandsAreRefused()
    {
        LiveState live;
        live.show(libraryItem(arranged()), 6);
        QVERIFY(!runCommand(live, "next_slide"));       // already at the end
        QVERIFY(!runCommand(live, "goto_slide"));       // no index
        QVERIFY(!runCommand(live, "goto_slide", "x"));
        QVERIFY(!runCommand(live, "launch_rockets"));
        QCOMPARE(live.slideIndex(), 6);
        QCOMPARE(commandNames().size(), 35);
        QVERIFY(commandNames().contains(QStringLiteral("clear_lower_third")));
    }

    // Stage messages (#373).
    void aStageMessageShowsAndClearsAndChangesNothingElse()
    {
        const StageMessage wrapUp{QUuid::createUuid(), "Wrap up", 0};
        const StageMessage slower{QUuid::createUuid(), "Slower", 0};
        LiveState live;
        live.stageMessage()->setSaved({wrapUp, slower});
        live.show(libraryItem(arranged()), 2);
        const Content content = live.content();
        const Content next = live.nextContent();
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy messageChanged(live.stageMessage(), &StageMessageState::changed);

        QVERIFY(live.stageMessage()->text().isEmpty());
        QVERIFY(runCommand(live, "show_stage_message", wrapUp.id.toString(QUuid::WithoutBraces)));
        QCOMPARE(live.stageMessage()->text(), "Wrap up");
        QCOMPARE(live.stageMessage()->messageId(), wrapUp.id.toString(QUuid::WithoutBraces));
        QCOMPARE(messageChanged.size(), 1);
        QVERIFY(runCommand(live, "show_stage_message", slower.id.toString(QUuid::WithoutBraces)));
        QCOMPARE(live.stageMessage()->text(), "Slower");   // one at a time

        // The layers that the audience and livestream outputs draw haven't changed.
        QCOMPARE(live.content(), content);
        QCOMPARE(live.nextContent(), next);
        QVERIFY(live.lowerThird().regions.isEmpty());
        QVERIFY(!live.hasLowerThird());
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.cover(), LiveState::Cover::None);

        QVERIFY(runCommand(live, "clear_stage_message"));
        QVERIFY(live.stageMessage()->text().isEmpty());
        QVERIFY(live.stageMessage()->messageId().isEmpty());
        QCOMPARE(messageChanged.size(), 3);
        QVERIFY(runCommand(live, "clear_stage_message"));   // none up: like clear_text, still true
        QCOMPARE(messageChanged.size(), 3);
        QCOMPARE(changed.size(), 0);
        QCOMPARE(live.content(), content);
    }

    void aStageMessageNotInTheListIsRefused()
    {
        const StageMessage wrapUp{QUuid::createUuid(), "Wrap up", 0};
        LiveState live;
        live.stageMessage()->setSaved({wrapUp});
        QVERIFY(live.stageMessage()->show(wrapUp.id));
        QVERIFY(!runCommand(live, "show_stage_message"));
        QVERIFY(!runCommand(live, "show_stage_message", "x"));
        QVERIFY(!live.stageMessage()->show(QUuid::createUuid()));
        QCOMPARE(live.stageMessage()->text(), "Wrap up");   // still up
    }

    // Clear All, black and the logo act on the audience output. The stage keeps its text during
    // them, so it keeps its message too.
    void aStageMessageStaysUntilItsOwnClear()
    {
        const StageMessage wrapUp{QUuid::createUuid(), "Wrap up", 0};
        LiveState live;
        live.setLogo(QUuid::createUuid());
        live.stageMessage()->setSaved({wrapUp});
        const LiveItem a = libraryItem(arranged());
        live.show(a, 0);
        live.stageMessage()->show(wrapUp.id);
        for (const char *command : {"clear_text", "clear_lower_third", "clear_background", "clear_all", "black",
                                    "logo", "next_slide", "prev_slide"}) {
            QVERIFY2(runCommand(live, command), command);
            QCOMPARE(live.stageMessage()->text(), "Wrap up");
        }
        live.setService(QUuid::createUuid(), {a});
        live.clearService();
        live.show(a, 1);
        QCOMPARE(live.stageMessage()->text(), "Wrap up");
    }

    // Props (#376).
    void onlyTheOperatorPutsPropsUpAndTakesThemOff()
    {
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        const Prop welcome{.id = QUuid::createUuid(), .name = "Welcome", .text = "Hello"};
        const QString givingId = giving.id.toString(QUuid::WithoutBraces);
        LiveState live;
        live.setLogo(QUuid::createUuid());
        live.props()->setSaved({giving, welcome});
        const LiveItem a = libraryItem(arranged());
        live.show(a, 0);
        const Content content = live.content();
        QSignalSpy changed(&live, &LiveState::changed);
        QVERIFY(runCommand(live, "toggle_prop", givingId));
        QCOMPARE(live.props()->upIds(), QStringList{givingId});
        QCOMPARE(changed.size(), 0);
        QCOMPARE(live.content(), content);

        for (const char *command : {"clear_text", "clear_lower_third", "clear_background", "black", "logo",
                                    "next_slide", "prev_slide", "clear_stage_message"}) {
            QVERIFY2(runCommand(live, command), command);
            QCOMPARE(live.props()->upIds(), QStringList{givingId});
        }
        live.setService(QUuid::createUuid(), {a});
        live.goToItem(0);
        live.clearService();
        live.show(a, 1);
        QCOMPARE(live.props()->upIds(), QStringList{givingId});

        QVERIFY(runCommand(live, "toggle_prop", givingId));
        QCOMPARE(live.props()->count(), 0);
        QVERIFY(!runCommand(live, "toggle_prop", QUuid::createUuid().toString()));
        QVERIFY(!runCommand(live, "toggle_prop"));

        changed.clear();
        runCommand(live, "toggle_prop", givingId);
        runCommand(live, "toggle_prop", welcome.id.toString(QUuid::WithoutBraces));
        QVERIFY(runCommand(live, "clear_props"));
        QCOMPARE(live.props()->count(), 0);
        QVERIFY(runCommand(live, "clear_props"));   // none up: like clear_text, still true
        QCOMPARE(changed.size(), 0);
    }

    void clearAllTakesOffThePropsToo()
    {
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        LiveState live;
        live.props()->setSaved({giving});
        live.show(libraryItem(arranged()), 0);
        live.props()->toggle(giving.id);
        QVERIFY(runCommand(live, "clear_all"));
        QCOMPARE(live.props()->count(), 0);

        // This also holds when every layer is already cleared, a case where clearAll returns early.
        live.props()->toggle(giving.id);
        int upWhenAllCleared = -1;
        connect(&live, &LiveState::allCleared, this, [&] { upWhenAllCleared = live.props()->count(); });
        QVERIFY(runCommand(live, "clear_all"));
        QCOMPARE(upWhenAllCleared, 0);
    }

    void propsFindTheirPicturesAsTheLayersDo()
    {
        const Prop logo{.id = QUuid::createUuid(), .name = "Logo", .kind = PropKind::Picture, .media = QUuid::createUuid()};
        LiveState live;
        live.setMediaCheck([](const QUuid &) { return MediaCheck{.status = MediaStatus::Ok, .path = "/media/logo.png"}; });
        live.props()->setSaved({logo});
        live.props()->toggle(logo.id);
        QCOMPARE(live.props()->live().first().picture, "/media/logo.png");
    }

    // Stage timers (#372).
    void stageTimerCommandsChangeNothingElse()
    {
        const StageTimer sermon{QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, 300, {}, {}};
        QDateTime now(QDate(2026, 12, 20), QTime(10, 0));
        LiveState live;
        StageTimerState &timer = *live.stageTimer();
        timer.setClock([&now] { return now; });
        timer.setSaved({sermon});
        live.show(libraryItem(arranged()), 2);
        const Content content = live.content();
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy timerChanged(&timer, &StageTimerState::changed);

        for (const char *command : {"start_stage_timer", "pause_stage_timer", "restart_stage_timer", "clear_stage_timer"})
            QVERIFY2(!runCommand(live, command), command);   // nothing to do
        QVERIFY(!runCommand(live, "start_stage_timer", "x"));
        QCOMPARE(timerChanged.size(), 0);

        QVERIFY(runCommand(live, "start_stage_timer", sermon.id.toString(QUuid::WithoutBraces)));
        now = now.addSecs(60);
        QCOMPARE(timer.live().text(now), "4:00");
        QVERIFY(runCommand(live, "pause_stage_timer"));
        now = now.addSecs(60);
        QCOMPARE(timer.live().text(now), "4:00");
        QVERIFY(runCommand(live, "pause_stage_timer"));   // and resumes
        now = now.addSecs(60);
        QCOMPARE(timer.live().text(now), "3:00");
        QVERIFY(runCommand(live, "restart_stage_timer"));
        QCOMPARE(timer.live().text(now), "5:00");
        QVERIFY(runCommand(live, "clear_stage_timer"));
        QCOMPARE(timer.live().text(now), "");
        QCOMPARE(timerChanged.size(), 5);

        // The audience and livestream outputs draw LiveState's layers, which haven't changed.
        QCOMPARE(changed.size(), 0);
        QCOMPARE(live.content(), content);
        QVERIFY(!live.hasLowerThird());
    }

    // As with a stage message, what the operator does to the audience output doesn't affect the timer.
    void aStageTimerRunsUntilItsOwnClear()
    {
        const StageTimer sermon{QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, 300, {}, {}};
        LiveState live;
        live.setLogo(QUuid::createUuid());
        live.stageTimer()->setSaved({sermon});
        const LiveItem a = libraryItem(arranged());
        live.show(a, 0);
        QVERIFY(live.stageTimer()->start(sermon.id));
        const LiveStageTimer running = live.stageTimer()->live();
        for (const char *command : {"clear_text", "clear_lower_third", "clear_background", "clear_all", "black",
                                    "logo", "next_slide", "prev_slide", "clear_stage_message"}) {
            QVERIFY2(runCommand(live, command), command);
            QCOMPARE(live.stageTimer()->live(), running);
        }
        live.setService(QUuid::createUuid(), {a});
        live.clearService();
        live.show(a, 1);
        QCOMPARE(live.stageTimer()->live(), running);
    }

    // A slide's hot key (#532) runs goto_song_slide with [song id, slide key].
    void gotoSongSlideCommand()
    {
        Song song = arranged();
        song.id = QUuid::createUuid();
        const QString songId = song.id.toString(QUuid::WithoutBraces);
        LiveState live;
        live.show(libraryItem(song), 0);
        QVERIFY(runCommand(live, "goto_song_slide", QVariantList{songId, slideKey(song.groups[3].id, 0)}));
        QCOMPARE(live.slideIndex(), 5);
        QVERIFY(!runCommand(live, "goto_song_slide"));
        QVERIFY(!runCommand(live, "goto_song_slide", songId));
        QVERIFY(!runCommand(live, "goto_song_slide", QVariantList{songId, slideKey(song.groups[1].id, 0), 1}));
        QCOMPARE(live.slideIndex(), 5);
        QCOMPARE(commandText("goto_song_slide", QVariantList{songId, slideKey(song.groups[1].id, 0)}), "Go to Song Slide");
    }

    // The argument reads back as the song slide it was made from, and nothing else reads as one.
    void aSongSlideArgumentReadsBack()
    {
        const SongSlideRef slide{QUuid::createUuid(), QUuid::createUuid(), 2};
        const QVariant arg = songSlideArgument(slide);
        QCOMPARE(arg.toList().size(), 2);
        QCOMPARE(songSlideRef(arg), slide);
        QCOMPARE(songSlideRef(QJsonValue::fromVariant(arg).toVariant()), slide);   // as the library stores it
        QVERIFY(!songSlideRef({}));
        QVERIFY(!songSlideRef(arg.toList().value(0)));
        QVERIFY(!songSlideRef(QVariantList{"song", arg.toList()[1]}));
        QVERIFY(!songSlideRef(QVariantList{arg.toList()[0], "chorus/1"}));
        QVERIFY(!songSlideRef(arg.toList() + QVariantList{1}));
    }

    // The cue log (#383) names what a cue ran the way the Mappings pane does, by title, with
    // slides and items counted from 1.
    void commandTextReadsAsTheOperatorSetsIt()
    {
        QCOMPARE(commandText("next_slide", {}), "Next Slide");
        QCOMPARE(commandText("goto_slide", 2), "Go to Slide 3");
        QCOMPARE(commandText("goto_item", 0), "Go to Item 1");
        QCOMPARE(commandText("goto_item", QVariantList{4, 1}), "Go to Item 5, slide 2");
        QCOMPARE(commandText("goto_group", "C"), "Go to Group C");
        QCOMPARE(commandText("launch_rockets", QVariantList{3, 4}), "launch_rockets 3 4");
        // An argument that's missing or unreadable isn't read as slide or item 1.
        QCOMPARE(commandText("goto_slide", {}), "Go to Slide");
        QCOMPARE(commandText("goto_slide", "x"), "Go to Slide");
        QCOMPARE(commandText("goto_item", QVariantList{}), "Go to Item");
        QCOMPARE(commandText("goto_item", QVariantList{2, "x"}), "Go to Item 3");
        QCOMPARE(commandText("goto_group", {}), "Go to Group");
    }

    // The app log keeps the name and argument as stored too, for grepping.
    void commandCodeIsTheStoredNameAndArgument()
    {
        QCOMPARE(commandCode("next_slide", {}), "next_slide");
        QCOMPARE(commandCode("goto_slide", 2), "goto_slide 2");
        QCOMPARE(commandCode("goto_item", QVariantList{4, 1}), "goto_item 4 1");
    }

    void songIdNamesTheLiveSong()
    {
        LiveState live;
        QVERIFY(live.songId().isEmpty());
        Song s = sample();
        s.id = QUuid::createUuid();
        live.show(libraryItem(s));
        QCOMPARE(live.songId(), s.id.toString(QUuid::WithoutBraces));
    }

    // #514: the slide menu protects the slide on air by song id and slide key, whichever item,
    // service or the library it went live from.
    void slideKeyNamesTheLiveSongSlide()
    {
        LiveState live;
        QVERIFY(live.slideKey().isEmpty());
        Song song = arranged();
        song.id = QUuid::createUuid();
        const QUuid chorus = song.groups[1].id;
        QVERIFY(live.show(libraryItem(song), 4));   // the second chorus
        QCOMPARE(live.slideKey(), chorus.toString(QUuid::WithoutBraces) + "/0");
        QVERIFY(live.goToSlide(1));
        QCOMPARE(live.slideKey(), song.groups[0].id.toString(QUuid::WithoutBraces) + "/1");
    }

    void noSongSlideHasNoKey()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QVERIFY(live.next());
        QVERIFY(live.slideKey().size() > 2);
        QVERIFY(live.goToSlide(4));
        QVERIFY(live.next());   // past the placeholder
        QVERIFY(live.goToSlide(6));
        QVERIFY(live.next());
        QCOMPARE(live.currentText(), QStringLiteral("Welcome!"));
        QVERIFY(live.slideKey().isEmpty());
    }

    void aRepeatedGroupsSlidesAreAllOnAir()
    {
        LiveState live;
        Song song = arranged();
        song.id = QUuid::createUuid();
        const QString id = song.id.toString(QUuid::WithoutBraces);
        const QString chorus = song.groups[1].id.toString(QUuid::WithoutBraces) + "/0";
        const QString verse = song.groups[0].id.toString(QUuid::WithoutBraces);
        QVERIFY(live.show(libraryItem(song), 4));   // the second of three choruses
        QVERIFY(live.isOnAir(id, chorus));          // the first chorus has the same key
        QVERIFY(!live.isOnAir(id, verse + "/0"));
        QVERIFY(!live.isOnAir(id, QString()));
        QVERIFY(!live.isOnAir(QUuid::createUuid().toString(QUuid::WithoutBraces), chorus));
    }

    void theSameSongInAnotherItemOrFromTheLibraryIsOnAir()
    {
        Song song = arranged();
        song.id = QUuid::createUuid();
        const QString id = song.id.toString(QUuid::WithoutBraces);
        const QString key = song.groups[2].id.toString(QUuid::WithoutBraces) + "/0";
        const QList<LiveItem> twice = {liveItem(songItem(song), song, templateSet({}), {}),
                                       liveItem(songItem(song), song, templateSet({}), {})};
        LiveState live;
        live.setService(QUuid::createUuid(), twice);
        QVERIFY(live.next());                      // item 0, slide 0
        QVERIFY(live.goToSlide(3));                // Verse 2
        QVERIFY(live.isOnAir(id, key));
        QVERIFY(live.goToSlide(6));
        QVERIFY(live.next());                      // item 1, slide 0
        QCOMPARE(live.itemIndex(), 1);
        QVERIFY(!live.isOnAir(id, key));
        QVERIFY(live.goToSlide(3));
        QVERIFY(live.isOnAir(id, key));            // the other item's tile names the same slide

        LiveState fromLibrary;
        QVERIFY(fromLibrary.show(libraryItem(song), 3));
        QVERIFY(fromLibrary.isOnAir(id, key));
    }

    void removingASlideBeforeTheLiveOneInItsGroupChangesAir()
    {
        Song song;
        song.id = QUuid::createUuid();
        song.title = "Three verses";
        song.groups = {Group{QUuid::createUuid(), "Verse", "", {"a", "b", "c"}},
                       Group{QUuid::createUuid(), "Chorus", "", {"x", "y"}}};
        song.arrangements = {Arrangement{QUuid::createUuid(), "Default", {song.groups[0].id, song.groups[1].id}, {}}};
        const QString id = song.id.toString(QUuid::WithoutBraces);
        const auto key = [&](int group, int index) {
            return song.groups[group].id.toString(QUuid::WithoutBraces) + "/" + QString::number(index);
        };
        LiveState live;
        QVERIFY(live.show(libraryItem(song), 1));   // Verse's b
        QVERIFY(live.removingChangesAir(id, key(0, 0)));    // renumbers b
        QVERIFY(live.removingChangesAir(id, key(0, 1)));    // b itself
        QVERIFY(!live.removingChangesAir(id, key(0, 2)));   // after b
        QVERIFY(!live.removingChangesAir(id, key(1, 0)));   // another group
        QVERIFY(!live.removingChangesAir(QUuid::createUuid().toString(QUuid::WithoutBraces), key(0, 0)));
        QVERIFY(!live.removingChangesAir(id, QStringLiteral("nonsense")));
        QVERIFY(!live.removingChangesAir(id, key(0, 0).left(key(0, 0).size() - 1) + "x"));
    }

    // Pasting a slide after an earlier slide of the live slide's group renumbers the live slide, as
    // removing one does (#530). Pasting after the live slide itself leaves its number unchanged.
    void pastingAfterASlideBeforeTheLiveOneInItsGroupChangesAir()
    {
        Song song;
        song.id = QUuid::createUuid();
        song.title = "Three verses";
        song.groups = {Group{QUuid::createUuid(), "Verse", "", {"a", "b", "c"}},
                       Group{QUuid::createUuid(), "Chorus", "", {"x", "y"}}};
        song.arrangements = {Arrangement{QUuid::createUuid(), "Default", {song.groups[0].id, song.groups[1].id}, {}}};
        const QString id = song.id.toString(QUuid::WithoutBraces);
        const auto key = [&](int group, int index) {
            return song.groups[group].id.toString(QUuid::WithoutBraces) + "/" + QString::number(index);
        };
        LiveState live;
        QVERIFY(!live.insertingAfterChangesAir(id, key(0, 0)));   // nothing on air
        QVERIFY(live.show(libraryItem(song), 1));   // Verse's b
        QVERIFY(live.insertingAfterChangesAir(id, key(0, 0)));    // lands before b
        QVERIFY(!live.insertingAfterChangesAir(id, key(0, 1)));   // lands after b
        QVERIFY(!live.insertingAfterChangesAir(id, key(0, 2)));
        QVERIFY(!live.insertingAfterChangesAir(id, key(1, 0)));   // another group
        QVERIFY(!live.insertingAfterChangesAir(QUuid::createUuid().toString(QUuid::WithoutBraces), key(0, 0)));
        QVERIFY(!live.insertingAfterChangesAir(id, QStringLiteral("nonsense")));
    }

    void nextCrossesGroups()
    {
        LiveState live;
        live.show(libraryItem(sample()), 2);   // last verse slide
        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 3);
        QCOMPARE(live.groupLabel(), QStringLiteral("Chorus"));
        QCOMPARE(live.groupColor(), QStringLiteral("#cc004f"));
        QVERIFY(live.previous());
        QCOMPARE(live.groupLabel(), QStringLiteral("Verse 1"));
        QCOMPARE(live.currentSlide()->indexInGroup, 1);
    }

    void nextIntoARepeatOfTheSameGroup()
    {
        LiveState live;
        live.show(libraryItem(sample()), 3);
        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 4);
        QCOMPARE(live.currentSlide()->step, 3);   // the second chorus, not the first
    }

    void stopsAtTheEnds()
    {
        LiveState live;
        live.show(libraryItem(sample()), 4);
        QSignalSpy spy(&live, &LiveState::changed);
        QVERIFY(!live.next());
        QCOMPARE(live.slideIndex(), 4);
        QVERIFY(live.nextText().isEmpty());

        live.goToSlide(0);
        spy.clear();
        QVERIFY(!live.previous());
        QCOMPARE(live.slideIndex(), 0);
        QCOMPARE(spy.count(), 0);   // outputs don't redraw for a no-op
    }

    void goToSlideRejectsOutOfRange()
    {
        LiveState live;
        live.show(libraryItem(sample()), 2);
        QVERIFY(!live.goToSlide(5));
        QVERIFY(!live.goToSlide(-1));
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(live.goToSlide(4));
        QCOMPARE(live.slideIndex(), 4);
    }

    void clearTextKeepsThePosition()
    {
        LiveState live;
        live.show(libraryItem(sample()), 1);
        QSignalSpy spy(&live, &LiveState::changed);
        live.clearText();
        QVERIFY(live.textCleared());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(live.slideIndex(), 1);
        // The text stays readable; each output decides what clearing hides.
        QCOMPARE(live.currentText(), QStringLiteral("Joy to the world"));
        live.clearText();
        QCOMPARE(spy.count(), 1);   // already cleared
    }

    void stepAfterClearTextShowsTheNextSlide()
    {
        LiveState live;
        live.show(libraryItem(sample()), 1);
        live.clearText();
        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(!live.textCleared());
    }

    void goToTheCurrentSlideBringsTextBack()
    {
        LiveState live;
        live.show(libraryItem(sample()), 1);
        live.clearText();
        QVERIFY(live.goToSlide(1));
        QVERIFY(!live.textCleared());
    }

    void clearTextAtTheEndStaysCleared()
    {
        LiveState live;
        live.show(libraryItem(sample()), 4);
        live.clearText();
        QVERIFY(!live.next());
        QVERIFY(live.textCleared());
    }

    void clearBackgroundLeavesTheText()
    {
        LiveState live;
        live.show(libraryItem(sample()), 1);
        live.clearBackground();
        QVERIFY(live.backgroundCleared());
        QVERIFY(!live.textCleared());
        // Moving between slides doesn't bring the background back.
        live.next();
        QVERIFY(live.backgroundCleared());
    }

    void clearAllClearsBothAndKeepsThePosition()
    {
        LiveState live;
        live.show(libraryItem(sample()), 2);
        QSignalSpy spy(&live, &LiveState::changed);
        live.clearAll();
        QVERIFY(live.textCleared());
        QVERIFY(live.backgroundCleared());
        QCOMPARE(spy.count(), 1);
        live.clearAll();
        QCOMPARE(spy.count(), 1);

        QVERIFY(live.next());   // carries on from where it was
        QCOMPARE(live.slideIndex(), 3);
        QVERIFY(!live.textCleared());
    }

    void showingANewSongBringsTextBack()
    {
        LiveState live;
        live.show(libraryItem(sample()), 1);
        live.clearText();
        live.show(libraryItem(sample()));
        QVERIFY(!live.textCleared());
        QCOMPARE(live.slideIndex(), 0);
    }

    void showWithABadIndexKeepsTheSongLiveWithNoSlide()
    {
        LiveState live;
        QVERIFY(!live.show(libraryItem(sample()), 9));
        QCOMPARE(live.songTitle(), QStringLiteral("Joy to the World"));
        QVERIFY(!live.hasSlide());
        QVERIFY(live.nextText().isEmpty());
        QVERIFY(live.next());   // Next lands on the first slide
        QCOMPARE(live.slideIndex(), 0);
    }

    void emptyArrangementHasNoSlides()
    {
        Song s = sample();
        s.arrangements = {Arrangement{QUuid::createUuid(), "Empty", {}, {}}};
        LiveState live;
        QVERIFY(!live.show(libraryItem(s)));
        QCOMPARE(live.slideCount(), 0);
        QVERIFY(!live.hasSlide());
        QVERIFY(!live.next());
        QVERIFY(!live.previous());
    }

    void showsTheRequestedArrangement()
    {
        Song s = sample();
        s.arrangements << Arrangement{QUuid::createUuid(), "Chorus only", {s.groups[2].id}, {}};
        LiveState live;
        QVERIFY(live.show(libraryItem(s, s.arrangements[1].id)));
        QCOMPARE(live.slideCount(), 1);
        QCOMPARE(live.groupLabel(), QStringLiteral("Chorus"));
    }

    // #51: a service, run from Next and Previous.
    void nextStartsTheServiceAndCrossesItemsSkippingThoseWithoutSlides()
    {
        LiveState live;
        const QUuid id = QUuid::createUuid();
        live.setService(id, service());
        QVERIFY(!live.hasSlide());
        QVERIFY(live.next());   // nothing live: the first item with slides (past the header)
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 0);
        QCOMPARE(live.serviceIdString(), id.toString(QUuid::WithoutBraces));
        QVERIFY(live.goToSlide(4));
        QVERIFY(live.next());   // past the placeholder
        QCOMPARE(live.itemIndex(), 3);
        QCOMPARE(live.slideIndex(), 0);
        QCOMPARE(live.songTitle(), QStringLiteral("Arranged"));
        QVERIFY(live.goToSlide(6));
        QVERIFY(live.next());
        QCOMPARE(live.itemIndex(), 4);
        QCOMPARE(live.currentText(), QStringLiteral("Welcome!"));
        QVERIFY(!live.next());   // the end of the service
        QCOMPARE(live.itemIndex(), 4);
    }

    void previousGoesToThePreviousItemsLastSlide()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QVERIFY(live.goToItem(3));
        live.clearText();
        QVERIFY(live.previous());
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 4);
        QVERIFY(!live.textCleared());
        QVERIFY(live.goToSlide(0));
        QVERIFY(!live.previous());   // only a header before it
        QCOMPARE(live.itemIndex(), 1);
    }

    void goToItemTakesAnItemLiveAtASlide()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QVERIFY(live.goToItem(3, 2));
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(live.goToItem(1, -1));
        QCOMPARE(live.slideIndex(), 4);
        QVERIFY(!live.goToItem(0));      // a header
        QVERIFY(!live.goToItem(2));      // a placeholder
        QVERIFY(!live.goToItem(3, 7));
        QVERIFY(!live.goToItem(5));
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 4);
    }

    void gotoItemCommand()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QVERIFY(runCommand(live, "goto_item", 3));
        QCOMPARE(live.itemIndex(), 3);
        QVERIFY(runCommand(live, "goto_item", QVariantList{1, 2}));
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(runCommand(live, "goto_item", "4"));   // as --command goto_item=4 passes it
        QCOMPARE(live.itemIndex(), 4);
        QVERIFY(!runCommand(live, "goto_item"));
        QVERIFY(!runCommand(live, "goto_item", "x"));
        QVERIFY(!runCommand(live, "goto_item", QVariantList{1, "x"}));
        QVERIFY(!runCommand(live, "goto_item", 0));
        QCOMPARE(live.itemIndex(), 4);
    }

    // Where Next goes, for the grid's NEXT mark (#156): on in the live item, then the next
    // item with slides; with nothing live, the service's first.
    void nextSaysWhereNextGoes()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QCOMPARE(live.nextItemIndex(), 1);   // nothing live: past the header
        QCOMPARE(live.nextSlideIndex(), 0);
        QVERIFY(live.goToItem(1));
        QCOMPARE(live.nextItemIndex(), 1);
        QCOMPARE(live.nextSlideIndex(), 1);
        QVERIFY(live.goToSlide(4));
        QCOMPARE(live.nextItemIndex(), 3);   // past the placeholder
        QCOMPARE(live.nextSlideIndex(), 0);
        QVERIFY(live.goToItem(4));
        QCOMPARE(live.nextItemIndex(), -1);   // the end of the service
        QCOMPARE(live.nextSlideIndex(), -1);

        live.show(libraryItem(arranged()), 5);
        QCOMPARE(live.nextItemIndex(), -1);   // not a service item
        QCOMPARE(live.nextSlideIndex(), 6);
        QVERIFY(live.next());
        QCOMPARE(live.nextSlideIndex(), -1);   // the song's end
    }

    // The stage's next slide is where Next goes (#391). Past the item's end, it's in the next item
    // with slides, skipping headers and placeholders. When that slide has no text, the stage shows
    // the item's title.
    void nextTextLooksAheadAcrossTheService()
    {
        const QUuid asset = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{asset}}.fn());
        QList<LiveItem> items = service();
        items.insert(4, mediaItem(asset, "Announcements"));   // between arranged() and Welcome
        live.setService(QUuid::createUuid(), items);
        QVERIFY(live.nextText().isEmpty());   // no slide showing

        QVERIFY(live.goToItem(1, 3));
        QCOMPARE(live.nextText(), QStringLiteral("And heaven and nature sing"));   // within the song
        QVERIFY(live.next());
        QCOMPARE(live.nextText(), QStringLiteral("v1a"));   // past the placeholder
        QVERIFY(live.goToItem(3, 6));
        QCOMPARE(live.nextText(), QStringLiteral("Announcements"));   // no text: its title
        QVERIFY(live.next());
        QCOMPARE(live.nextText(), QStringLiteral("Welcome!"));
        QVERIFY(live.next());
        QVERIFY(live.nextText().isEmpty());   // the end of the service

        // The service's first song starts with a blank intro, so the stage shows the song's title.
        items.prepend(liveItem(textItem("Call to worship", "Come, let us sing"), std::nullopt, templateSet({}), {}));
        live.setService(QUuid::createUuid(), items);
        QVERIFY(live.goToItem(0));
        QCOMPARE(live.nextText(), QStringLiteral("Joy to the World"));
    }

    // Where Next stops, the stage says whether the service or only the song is over (#391).
    void endTextSaysEndOfServiceOnlyAtItsLastSlide()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QCOMPARE(live.endText(), QString());   // nothing showing
        QVERIFY(live.goToItem(3, 6));
        QCOMPARE(live.endText(), QString());   // Welcome comes next
        QVERIFY(live.goToItem(4));
        QCOMPARE(live.endText(), QStringLiteral("(end of service)"));

        live.show(libraryItem(sample()), 4);
        QCOMPARE(live.endText(), QStringLiteral("(end of song)"));   // a library song's end isn't the service's
    }

    // The stage draws the text of the current and next slides unchanged, so a reading's text has no markup in it (#639).
    void aReadingsTextIsItsWords_data()
    {
        QTest::addColumn<QString>("markup");
        QTest::addColumn<QString>("words");
        QTest::newRow("verse number") << "<font size=\"1\">3</font> And there appeared" << "3 And there appeared";
        QTest::newRow("small capitals") << "the L<font size=\"2\">ORD</font> God" << "the LORD God";
        QTest::newRow("italics") << "that <i>was</i> there" << "that was there";
        QTest::newRow("words of Jesus") << "said, <font color=\"#ff5a5a\">Follow me.</font>" << "said, Follow me.";
        QTest::newRow("line break") << "the end.<br>KJV" << "the end.\nKJV";
        QTest::newRow("escapes") << "Aaron &amp; Hur &lt;b&gt; &quot;so&quot; &amp;amp;" << "Aaron & Hur <b> \"so\" &amp;";
    }

    void aReadingsTextIsItsWords()
    {
        QFETCH(QString, markup);
        QFETCH(QString, words);
        LiveState live;
        live.show(reading({"Before", markup}), 0);
        QCOMPARE(live.nextText(), words);
        QVERIFY(live.next());
        QCOMPARE(live.currentText(), words);
    }

    // For a side-by-side reading, the next slide gives only the first translation, as the current slide does (#639).
    void aSideBySideReadingsTextIsItsFirstTranslation()
    {
        Song s;
        s.title = "Acts 2:3";
        for (const char *verse : {"3", "4"}) {
            Group g{QUuid::createUuid(), "Acts 2", {}, {QStringLiteral("%1 First\n%1 Second").arg(verse)}};
            g.regionText = {{"main", QStringLiteral("%1 First").arg(verse)}, {"main_2", QStringLiteral("%1 Second").arg(verse)}};
            s.groups << g;
        }
        const ServiceItem item{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Scripture, .title = s.title};
        LiveState live;
        live.show(liveItem(item, s, templateSet({}), {}), 0);
        QCOMPARE(live.currentText(), QStringLiteral("3 First"));
        QCOMPARE(live.nextText(), QStringLiteral("4 First"));
    }

    // The look-ahead into a service's next item handles a reading the same way (#639).
    void theNextItemsReadingIsItsWords()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), {liveItem(textItem("Welcome", "Hello"), std::nullopt, templateSet({}), {}),
                                              reading({"<font size=\"1\">1</font> The L<font size=\"2\">ORD</font>"})});
        QVERIFY(live.goToItem(0));
        QCOMPARE(live.nextText(), QStringLiteral("1 The LORD"));
    }

    // Lyrics and text items are plain text, so a typed tag shows as typed (#639).
    void typedTagsStayInLyricsAndTextItems()
    {
        const QString typed = QStringLiteral("<b>Holy</b> &amp; true");
        Song song = sample();
        song.groups[1].slides = {typed, typed};
        LiveState live;
        live.show(libraryItem(song), 1);
        QCOMPARE(live.currentText(), typed);
        QCOMPARE(live.nextText(), typed);
        live.show(liveItem(textItem("Welcome", typed), std::nullopt, templateSet({}), {}), 0);
        QCOMPARE(live.currentText(), typed);
    }

    // After an item's last slide, the stage names the kind of item that ended (#639).
    void endTextNamesWhatEnded()
    {
        Song deck;
        deck.title = "Sermon";
        deck.groups = {Group{QUuid::createUuid(), {}, {}, {QString()}}};
        const ServiceItem deckItem{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Presentation, .title = "Sermon"};
        const QUuid asset = QUuid::createUuid();

        LiveState live;
        live.setMediaCheck(FakeMedia{{asset}}.fn());
        QCOMPARE(live.endText(), QString());   // nothing showing
        live.show(reading({"One", "Two"}), 0);
        QCOMPARE(live.endText(), QString());   // another slide comes next
        QVERIFY(live.next());
        QCOMPARE(live.endText(), QStringLiteral("(end of reading)"));
        live.show(libraryItem(sample()), 4);
        QCOMPARE(live.endText(), QStringLiteral("(end of song)"));
        live.show(liveItem(songItem(sample()), sample(), templateSet({}), {}), 4);
        QCOMPARE(live.endText(), QStringLiteral("(end of song)"));
        live.show(liveItem(deckItem, deck, templateSet({}), {}), 0);
        QCOMPARE(live.endText(), QStringLiteral("(end of presentation)"));
        live.show(liveItem(textItem("Welcome", "Hello"), std::nullopt, templateSet({}), {}), 0);
        QCOMPARE(live.endText(), QStringLiteral("(end of text)"));
        live.show(mediaItem(asset), 0);
        QCOMPARE(live.endText(), QStringLiteral("(end of media)"));
    }

    // The next slide's notes and group also cross into the next service item, as Next does (#391).
    void nextSlideNotesAndGroupLookAheadAcrossTheService()
    {
        Song a = sample();
        a.groups[2].fitSlideOverrides();
        a.groups[2].slideOverrides[0]["notes"] = QStringLiteral("Big finish");
        Song b = arranged();
        b.groups[0].color = QStringLiteral("#00a060");
        b.groups[0].fitSlideOverrides();
        b.groups[0].slideOverrides[0]["notes"] = QStringLiteral("Soft start");
        LiveState live;
        live.setService(QUuid::createUuid(), {songItemOf(a), liveItem(header("Response"), std::nullopt, templateSet({}), {}),
                                              songItemOf(b)});
        QVERIFY(live.nextSlideNotes().isEmpty());   // no slide showing
        QVERIFY(live.nextSlideGroupLabel().isEmpty());

        QVERIFY(live.goToItem(0, 2));
        QCOMPARE(live.nextSlideNotes(), QStringLiteral("Big finish"));
        QCOMPARE(live.nextSlideGroupLabel(), QStringLiteral("Chorus"));
        QCOMPARE(live.nextSlideGroupColor(), QStringLiteral("#cc004f"));
        QVERIFY(live.goToItem(0, 4));
        QCOMPARE(live.nextSlideNotes(), QStringLiteral("Soft start"));   // past the header
        QCOMPARE(live.nextSlideGroupLabel(), QStringLiteral("Verse 1"));
        QCOMPARE(live.nextSlideGroupColor(), QStringLiteral("#00a060"));
        QVERIFY(live.goToItem(2, 6));
        QVERIFY(live.nextSlideNotes().isEmpty());   // the end of the service
        QVERIFY(live.nextSlideGroupLabel().isEmpty());
        QVERIFY(live.nextSlideGroupColor().isEmpty());
    }

    // The next group in the arrangement starts after the current group, not at the next slide
    // (#391). A repeat of the same group counts. Past the item's last group, it's the next item's
    // first group.
    void nextArrangementGroupLooksPastTheCurrentGroup()
    {
        Song a = arranged();   // V1a V1b C V2 C B C
        a.groups[1].color = QStringLiteral("#cc004f");
        LiveState live;
        live.setService(QUuid::createUuid(), {songItemOf(a), liveItem(header("Response"), std::nullopt, templateSet({}), {}),
                                              songItemOf(sample())});
        QVERIFY(live.nextArrangementGroupLabel().isEmpty());   // no slide showing

        QVERIFY(live.goToItem(0, 0));
        QCOMPARE(live.nextSlideGroupLabel(), QStringLiteral("Verse 1"));   // the next slide's group
        QCOMPARE(live.nextArrangementGroupLabel(), QStringLiteral("Chorus"));
        QCOMPARE(live.nextArrangementGroupColor(), QStringLiteral("#cc004f"));
        QVERIFY(live.goToSlide(2));
        QCOMPARE(live.nextArrangementGroupLabel(), QStringLiteral("Verse 2"));
        QVERIFY(live.goToSlide(6));
        QCOMPARE(live.nextArrangementGroupLabel(), QStringLiteral("Intro"));   // past the header
        QCOMPARE(live.nextArrangementGroupColor(), QStringLiteral("#b3a624"));

        QVERIFY(live.goToItem(2, 3));   // the first of two choruses in a row
        QCOMPARE(live.nextArrangementGroupLabel(), QStringLiteral("Chorus"));
        QVERIFY(live.next());
        QVERIFY(live.nextArrangementGroupLabel().isEmpty());   // the end of the service
        QVERIFY(live.nextArrangementGroupColor().isEmpty());
    }

    // The stage's next slide image draws the text layer Next would show (#392), across the
    // service like nextText(). A media item carries no text, so the text up now stays, unless it's
    // cleared. Next doesn't bring cleared text back.
    void nextContentIsTheTextLayerNextShows()
    {
        const QUuid asset = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{asset}}.fn());
        QList<LiveItem> items = service();
        items.insert(4, mediaItem(asset, "Announcements"));   // between arranged() and Welcome
        live.setService(QUuid::createUuid(), items);
        QVERIFY(live.nextContent().regions.isEmpty());   // no slide showing

        QVERIFY(live.goToItem(1, 3));
        QCOMPARE(live.nextContent().regions.value("main").text, QStringLiteral("And heaven and nature sing"));
        QVERIFY(live.next());
        QCOMPARE(live.nextContent().regions.value("main").text, QStringLiteral("v1a"));   // past the placeholder
        QVERIFY(live.goToItem(3, 6));
        QCOMPARE(live.nextContent(), live.content());   // the media item leaves the chorus up
        live.clearText();
        QVERIFY(live.nextContent().regions.isEmpty());
        QVERIFY(live.next());
        QCOMPARE(live.nextContent().regions.value("main").text, QStringLiteral("Welcome!"));
        QVERIFY(live.next());
        QVERIFY(live.nextContent().regions.isEmpty());   // the end of the service
    }

    // The background the next slide image draws is the one Next asks for (#392): the slide's own,
    // else the service default when the layer is empty, else the one up now unless it's cleared.
    void nextBackgroundIsTheOneNextAsksFor()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid(), fallback = QUuid::createUuid();
        const QString aId = a.toString(QUuid::WithoutBraces), bId = b.toString(QUuid::WithoutBraces);
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b, fallback}}.fn());
        live.setService(QUuid::createUuid(), {songWithBackground(a), liveItem(textItem("Welcome", "Welcome!"), std::nullopt, templateSet({}), {}),
                                              songWithBackground(b)}, BackgroundRef::media(fallback));
        QVERIFY(live.nextBackgroundId().isEmpty());   // no slide showing

        QVERIFY(live.goToItem(0, 0));
        QCOMPARE(live.nextBackgroundId(), aId);
        QVERIFY(live.goToItem(0, -1));
        QCOMPARE(live.nextBackgroundId(), aId);   // the text slide carries none, so a stays
        live.clearBackground();
        QVERIFY(live.nextBackgroundId().isEmpty());   // and stays cleared
        QVERIFY(live.next());
        QCOMPARE(live.nextBackgroundId(), bId);
        QVERIFY(live.setBackground(BackgroundRef(), Transition{}));   // the operator's "None"
        QCOMPARE(live.nextBackgroundId(), bId);   // the slide's own wins over the default
        QVERIFY(live.goToItem(2, -1));
        QVERIFY(live.nextBackgroundId().isEmpty());   // the end of the service

        live.setService(QUuid::createUuid(), {liveItem(textItem("One", "1"), std::nullopt, templateSet({}), {}),
                                              liveItem(textItem("Two", "2"), std::nullopt, templateSet({}), {})}, BackgroundRef::media(fallback));
        QVERIFY(live.goToItem(0));
        QVERIFY(live.setBackground(BackgroundRef(), Transition{}));
        QCOMPARE(live.nextBackgroundId(), fallback.toString(QUuid::WithoutBraces));   // fills the empty layer
        QVERIFY(live.nextBackgroundColor().isEmpty());
        // A color default (#399) is named by its id, and its color is set for the stage to draw.
        live.setService(QUuid::createUuid(), live.serviceItems(), BackgroundRef::solid("#336699"));
        QCOMPARE(live.nextBackgroundId(), QStringLiteral("#336699"));
        QCOMPARE(live.nextBackgroundColor(), QStringLiteral("#336699"));

        // A default the player couldn't show isn't asked for again until the next item.
        live.setService(QUuid::createUuid(), {songItemOf(sample()), songItemOf(sample())}, BackgroundRef::media(fallback));
        QVERIFY(live.goToItem(0, 0));
        live.backgroundFailed(fallback, BackgroundLayer{}, QStringLiteral("It won't decode."));
        QVERIFY(live.nextBackgroundId().isEmpty());
        QVERIFY(live.goToSlide(4));
        QCOMPARE(live.nextBackgroundId(), fallback.toString(QUuid::WithoutBraces));
    }

    // The service the live item came from, which another service opened afterwards doesn't
    // change while that item is still on screen (#156).
    void theLiveItemKeepsItsService()
    {
        LiveState live;
        QCOMPARE(live.origin(), LiveState::Origin::Nowhere);
        const QUuid sunday = QUuid::createUuid();
        const QUuid evening = QUuid::createUuid();
        live.setService(sunday, service());
        QCOMPARE(live.liveServiceIdString(), QString());
        QCOMPARE(live.origin(), LiveState::Origin::Nowhere);   // a service is open, but nothing is live
        QVERIFY(live.goToItem(1));
        QCOMPARE(live.origin(), LiveState::Origin::Service);
        QCOMPARE(live.liveServiceIdString(), sunday.toString(QUuid::WithoutBraces));

        live.setService(evening, service());   // other items
        QCOMPARE(live.serviceIdString(), evening.toString(QUuid::WithoutBraces));
        QCOMPARE(live.liveServiceIdString(), sunday.toString(QUuid::WithoutBraces));
        QVERIFY(live.goToItem(1));
        QCOMPARE(live.liveServiceIdString(), evening.toString(QUuid::WithoutBraces));

        live.show(libraryItem(sample()));
        QCOMPARE(live.liveServiceIdString(), QString());
        // Nor does a service item that's in no service, such as a looked-up passage (#416).
        QVERIFY(live.goToItem(1));
        LiveItem lookedUp = service().value(1);
        lookedUp.source->id = QUuid::createUuid();
        QVERIFY(live.show(lookedUp));
        QCOMPARE(live.liveServiceIdString(), QString());
        QCOMPARE(live.origin(), LiveState::Origin::Passage);
        QVERIFY(live.goToItem(1));
        QCOMPARE(live.origin(), LiveState::Origin::Service);
        live.show(libraryItem(sample()));
        QCOMPARE(live.origin(), LiveState::Origin::Library);

        // A recovery names the service the item came from.
        const QList<LiveItem> items = service();
        LiveState restored;
        QVERIFY(restored.restore(items[1], 0, false, {}, sunday));
        QCOMPARE(restored.liveServiceIdString(), sunday.toString(QUuid::WithoutBraces));
    }

    void aSongFromTheLibraryIsNotAServiceItem()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), service());
        QVERIFY(live.goToItem(1));
        live.show(libraryItem(arranged()), 6);
        QCOMPARE(live.itemIndex(), -1);
        QVERIFY(live.itemIdString().isEmpty());
        QVERIFY(!live.next());   // stops at the song's end
        QVERIFY(live.goToSlide(0));
        QVERIFY(!live.previous());
    }

    void aChangedServiceCarriesOnFromTheLiveItem()
    {
        LiveState live;
        const QUuid id = QUuid::createUuid();
        QList<LiveItem> items = service();
        live.setService(id, items);
        QVERIFY(live.goToItem(1, 4));
        items.move(1, 4);   // the live song moved to the end
        QSignalSpy spy(&live, &LiveState::changed);
        live.setService(id, items);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(live.itemIndex(), 4);
        QCOMPARE(live.slideIndex(), 4);   // what's showing doesn't move
        QVERIFY(!live.next());
        QVERIFY(live.goToSlide(0));
        QVERIFY(live.previous());
        QCOMPARE(live.itemIndex(), 3);   // Welcome, now before it

        items.removeAt(3);   // the live item taken out: it keeps showing, and Next stays in it
        live.setService(id, items);
        QCOMPARE(live.itemIndex(), -1);
        QCOMPARE(live.currentText(), QStringLiteral("Welcome!"));
        QVERIFY(!live.next());
        QVERIFY(!live.previous());
    }

    // #93: setService() after a song edit refreshes the live item too (it used to keep
    // showing the old copy until the operator moved to another item).
    void setServiceRefreshesTheLiveItem()
    {
        QList<LiveItem> items = service();
        const QUuid id = QUuid::createUuid();
        LiveState live;
        live.setService(id, items);
        QVERIFY(live.goToItem(3, 1));
        const QString before = live.currentText();

        items[3].slides[1].slide.text = "edited";
        items[3].slides[1].content->regions["main"].text = "edited";
        live.setService(id, items);
        QCOMPARE(live.itemIndex(), 3);
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(live.currentText() != before);
        QCOMPARE(live.currentText(), QStringLiteral("edited"));
        QCOMPARE(live.content().regions["main"].text, QStringLiteral("edited"));
    }

    // #93 review: never a blank output. A live song deleted (its item now has no slides) or
    // grown past the limits keeps showing as it was, flagged, until the operator moves on.
    void aLiveItemThatCantShowAnyMoreStaysUpFlagged()
    {
        QList<LiveItem> items = service();
        const QUuid id = QUuid::createUuid();
        LiveState live;
        live.setService(id, items);
        QVERIFY(live.goToItem(3, 1));
        const QString shown = live.currentText();
        const Content content = live.content();
        QVERIFY(live.heldBack().isEmpty());

        LiveItem gone = liveItem(*items[3].source, std::nullopt, templateSet({}), {});   // song deleted
        items[3] = gone;
        live.setService(id, items);
        QCOMPARE(live.currentText(), shown);
        QCOMPARE(live.content(), content);
        QCOMPARE(live.itemIndex(), 3);
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(!live.heldBack().isEmpty());

        LiveItem tooBig = items[3];
        tooBig.error = "too many slides";
        QVERIFY(live.update(tooBig));   // the live one, but it can't show
        QCOMPARE(live.currentText(), shown);
        QVERIFY(!live.heldBack().isEmpty());

        QVERIFY(live.next());   // still the copy that was on screen
        QVERIFY(!live.heldBack().isEmpty());
        QVERIFY(live.goToItem(1, 0));   // another item: the flag goes
        QVERIFY(live.heldBack().isEmpty());
    }

    void restoreThenSetServicePicksTheServiceBackUp()
    {
        const QList<LiveItem> items = service();
        const QUuid id = QUuid::createUuid();
        LiveState live;
        live.restore(items[3], 6, true, {}, id);
        QCOMPARE(live.itemIndex(), -1);   // the service isn't loaded yet
        QCOMPARE(live.itemIdString(), items[3].id().toString(QUuid::WithoutBraces));
        QVERIFY(!live.next());
        live.setService(id, items);
        QCOMPARE(live.itemIndex(), 3);
        QVERIFY(live.textCleared());
        QVERIFY(live.next());
        QCOMPARE(live.itemIndex(), 4);
    }

    // #55: an imported sequence plays with forgiving labels and blank lyric-less steps, and
    // the journal (which keeps the live song) rebuilds exactly the same slides.
    void anImportedSequencePlaysForgivingly()
    {
        Song song;
        song.id = QUuid::createUuid();
        song.title = "Example";
        song.groups = {Group{QUuid::createUuid(), "Verse 1", "#0078cc", {"v1"}},
                       Group{QUuid::createUuid(), "PreChorus", "", {"pc"}},
                       Group{QUuid::createUuid(), "Chorus 1", "", {"c1", "c2"}}};
        ServiceItem item = songItem(song);
        item.customSequence = {"Intro", "Verse 1", "Pre Chorus 1", "Chorus", "Turnaround", "Bridge 2", "Chorus", "Ending"};
        const LiveItem live = liveItem(item, song, templateSet({}), {});
        QStringList texts;
        QStringList labels;
        QList<SongSlide> liveSlides;
        for (const LiveSlide &l : live.slides) {
            const SongSlide &s = l.slide;
            liveSlides << s;
            texts << s.text;
            labels << s.groupLabel;
        }
        QCOMPARE(texts, (QStringList{"", "v1", "pc", "c1", "c2", "", "c1", "c2", ""}));
        QCOMPARE(labels, (QStringList{"Intro", "Verse 1", "PreChorus", "Chorus 1", "Chorus 1", "Turnaround", "Chorus 1",
                                      "Chorus 1", "Ending"}));
        QCOMPARE(songSlides(live.song, live.arrangement), liveSlides);    // what recovery does
        QCOMPARE(liveItem(item, song, templateSet({}), {}), live);                              // same ids every load
        QCOMPARE(live.song.groups.size(), 6);                              // three blanks added to the live copy
        QCOMPARE(song.groups.size(), 3);                                   // never to the library's song

        // A repeated lyric-less label reuses its one blank group.
        item.customSequence = {"Intro", "Verse 1", "Intro"};
        QCOMPARE(liveItem(item, song, templateSet({}), {}).song.groups.size(), 4);

        // Only lyric-less labels: nothing names the song's own groups, so its arrangement stands.
        item.customSequence = {"Intro", "Ending"};
        QCOMPARE(liveItem(item, song, templateSet({}), {}).song.groups.size(), 3);
    }

    void liveItemsForEachKind()
    {
        Song song = arranged();
        song.id = QUuid::createUuid();
        ServiceItem item = songItem(song);
        QCOMPARE(liveItem(item, song, templateSet({}), {}).slides.size(), 7);
        QVERIFY(liveItem(item, std::nullopt, templateSet({}), {}).slides.isEmpty());   // the song couldn't load

        song.arrangements << Arrangement{QUuid::createUuid(), "Short", {song.groups[3].id}, {}};
        item.arrangement = song.arrangements[1].id;
        QCOMPARE(liveItem(item, song, templateSet({}), {}).slides.size(), 1);

        // Planning Center's order for the day, by label. A lyric-less label with no group
        // ("Outro") is a blank slide (#55); another label naming no group is left out.
        item.customSequence = {"chorus", "Verse 2", "Outro", "Vamp", "Chorus"};
        const LiveItem custom = liveItem(item, song, templateSet({}), {});
        QStringList labels;
        QList<SongSlide> customSlides;
        for (const LiveSlide &l : custom.slides) {
            labels << l.slide.groupLabel;
            customSlides << l.slide;
        }
        QCOMPARE(labels, (QStringList{"Chorus", "Verse 2", "Outro", "Chorus"}));
        QVERIFY(custom.slides[2].slide.isBlank());
        QCOMPARE(custom.arrangement, item.id);
        QCOMPARE(songSlides(custom.song, custom.arrangement), customSlides);   // the journal can rebuild it

        item.customSequence = {"Outro"};   // nothing matches: the arrangement stands
        QCOMPARE(liveItem(item, song, templateSet({}), {}).slides.size(), 1);

        const LiveItem text = liveItem(textItem("Welcome", "Welcome!\nSit anywhere"), std::nullopt, templateSet({}), {});
        QCOMPARE(text.slides.size(), 1);
        QCOMPARE(text.slides[0].slide.text, QStringLiteral("Welcome!\nSit anywhere"));
        QCOMPARE(text.song.title, QStringLiteral("Welcome"));
        const LiveItem blank = liveItem(textItem("Blank", ""), std::nullopt, templateSet({}), {});
        QCOMPARE(blank.slides.size(), 1);
        QVERIFY(blank.slides[0].slide.isBlank());
        QVERIFY(liveItem(header("Worship"), std::nullopt, templateSet({}), {}).slides.isEmpty());
    }

    // Outputs bind to properties by name (QML); check they're readable through the meta-object.
    void propertiesAreReadableByName()
    {
        LiveState live;
        live.show(libraryItem(sample()), 3);
        live.clearBackground();
        QCOMPARE(live.property("currentText").toString(), QStringLiteral("And heaven and nature sing"));
        QCOMPARE(live.property("groupLabel").toString(), QStringLiteral("Chorus"));
        QCOMPARE(live.property("slideIndex").toInt(), 3);
        QCOMPARE(live.property("backgroundCleared").toBool(), true);
    }

    // #98: the background layer. A slide changes only the layers it carries (plan 5.2).
    void theSameBackgroundAgainChangesNothing()
    {
        const QUuid still = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{still}}.fn());
        QVERIFY(live.setBackground(BackgroundRef::media(still), kFade));
        QSignalSpy changed(&live, &LiveState::changed);
        QVERIFY(live.setBackground(BackgroundRef::media(still), Transition{}));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(live.background().transition, kFade);   // still the one it arrived with
    }

    void aCarriedBackgroundBringsAClearedOneBack()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b}}.fn());
        live.setBackground(BackgroundRef::media(a), kFade);
        live.clearBackground();
        QVERIFY(live.setBackground(BackgroundRef::media(a), Transition{}));
        QVERIFY(!live.backgroundCleared());
        QCOMPARE(live.background().transition, kFade);

        live.clearBackground();
        QVERIFY(live.setBackground(BackgroundRef::media(b), Transition{}));
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(b), false, Transition{}}));
    }

    // A solid color (#399) has no file, so it always shows. It gets no media check and raises no alert.
    void aSolidColorBackgroundShowsWithoutAMediaCheck()
    {
        const QUuid still = QUuid::createUuid();
        LiveState live;
        int checks = 0;
        live.setMediaCheck([&checks](const QUuid &) {
            ++checks;
            MediaCheck gone;   // UnknownId
            gone.message = "gone";
            return gone;
        });
        QVERIFY(live.setBackground(BackgroundRef::solid("#336699"), kFade));
        QCOMPARE(checks, 0);
        QCOMPARE(live.backgroundId(), QStringLiteral("#336699"));
        QVERIFY(live.backgroundAlert().isEmpty());
        QVERIFY(live.fadeBackground());   // a color clears and comes back like any background
        QVERIFY(live.backgroundCleared());

        live.setMediaCheck(FakeMedia{{still}}.fn());
        QVERIFY(live.pickBackground(still.toString(QUuid::WithoutBraces)));
        QVERIFY(live.pickBackground("#000000"));   // the picker hands a color over as its id
        QVERIFY(!live.pickBackground("#bad"));   // refused: it never clears the layer
        QCOMPARE(live.backgroundId(), QStringLiteral("#000000"));
        QCOMPARE(live.background().background, BackgroundRef::solid("#000000"));
        QVERIFY(live.pickBackground(""));
        QVERIFY(live.backgroundId().isEmpty());
    }

    void aMissingBackgroundKeepsTheOldOneAndSaysSo()
    {
        const QUuid shown = QUuid::createUuid(), gone = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{shown}}.fn());
        live.show(libraryItem(sample()), 1);
        live.setBackground(BackgroundRef::media(shown), kFade);
        live.clearBackground();

        QVERIFY(!live.setBackground(BackgroundRef::media(gone), Transition{}));
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(shown), true, kFade}));
        QVERIFY2(live.backgroundAlert().contains("Sunrise.jpg"), qPrintable(live.backgroundAlert()));
        QVERIFY(live.next());   // the text still changes
        QCOMPARE(live.currentText(), QStringLiteral("Let earth receive her King"));

        live.showBackground();
        QVERIFY(live.setBackground(BackgroundRef::media(shown), Transition{}));
        QVERIFY(live.backgroundAlert().isEmpty());   // a background that shows ends the alert
    }

    // #414: the text layer's next change uses the operator's transition for the text in place of
    // the slide's, and so the template's, until the operator unsets it. LiveState never stores it
    // in the layer, so unsetting it brings back the slide's transition even for a slide already up.
    void theOperatorsTextTransitionWinsUntilLetGo()
    {
        const Transition dip{TransitionKind::Dip, 500};
        LiveItem item = libraryItem(sample());
        for (LiveSlide &s : item.slides)
            s.content->transition = kFade;   // as a slide override would set it
        LiveState live;
        live.show(item, 0);
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy operatorChanged(&live, &LiveState::operatorTransitionsChanged);

        live.setOperatorTransition(LiveState::Layer::Content, dip);
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), std::optional(dip));
        QCOMPARE(operatorChanged.count(), 1);
        QCOMPARE(changed.count(), 0);   // nothing on screen changes, so the outputs do nothing
        QCOMPARE(live.content().transition, dip);
        QVERIFY(live.next());
        QCOMPARE(live.content().transition, dip);

        const Transition push{TransitionKind::Push, 300};
        live.setOperatorTransition(LiveState::Layer::Content, push);
        live.clearText();
        QCOMPARE(live.content().transition, push);

        live.setOperatorTransition(LiveState::Layer::Content, std::nullopt);
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), std::nullopt);
        QCOMPARE(live.content().transition, kFade);   // the cleared slide's own again
        QVERIFY(live.next());
        QCOMPARE(live.content().transition, kFade);
        QCOMPARE(live.operatorTransition(LiveState::Layer::Background), std::nullopt);   // never set
    }

    // #414: the background layer's next change, whether a new background, Clear or Show, uses the
    // operator's transition in place of the one a slide, item or pick carries. The layer keeps its
    // own, which the journal records and which comes back when the operator unsets theirs.
    void theOperatorsBackgroundTransitionWinsUntilLetGo()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
        const Transition push{TransitionKind::Push, 700};
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b}}.fn());
        live.setBackground(BackgroundRef::media(a), Transition{});
        live.setOperatorTransition(LiveState::Layer::Background, push);
        QCOMPARE(live.background().transition, push);
        QCOMPARE(live.storedBackground().transition, Transition{});

        // Clear with a push, pick Template, then Show. The background comes back with its own transition, not push.
        live.clearBackground();
        QCOMPARE(live.background().transition, push);
        live.setOperatorTransition(LiveState::Layer::Background, std::nullopt);
        live.showBackground();
        BackgroundLayer shown{BackgroundRef::media(a), false, Transition{}};
        shown.shownAgain = true;
        QCOMPARE(live.background(), shown);

        const Transition dip{TransitionKind::Dip, 400};
        live.setOperatorTransition(LiveState::Layer::Background, dip);
        QVERIFY(live.setBackground(BackgroundRef::media(b), kFade));
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(b), false, dip}));
        QCOMPARE(live.storedBackground(), (BackgroundLayer{BackgroundRef::media(b), false, kFade}));
        live.setOperatorTransition(LiveState::Layer::Background, std::nullopt);
        QCOMPARE(live.background().transition, kFade);
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), std::nullopt);   // never set
    }

    // #414: the operator's transitions belong to the operator, not the service, so taking another
    // service live keeps them.
    void operatorTransitionsOutliveTheService()
    {
        const Transition dip{TransitionKind::Dip, 500};
        LiveState live;
        live.setOperatorTransition(LiveState::Layer::Content, dip);
        live.setOperatorTransition(LiveState::Layer::Background, dip);
        QVERIFY(live.goToServiceItem(QUuid::createUuid(), service(), {}, 1));
        QVERIFY(live.goToServiceItem(QUuid::createUuid(), service(), {}, 1));
        QCOMPARE(live.content().transition, dip);
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), std::optional(dip));
        QCOMPARE(live.operatorTransition(LiveState::Layer::Background), std::optional(dip));
    }

    // #414: QML changes them by name, as the template editor changes a template's, with {kind},
    // {ms} or both. Kind "" unsets the layer's, and LiveState remembers its kind and length for next
    // time, starting from a template's defaults. A change it can't take changes nothing.
    void qmlChangesOperatorTransitionsByName()
    {
        LiveState live;
        QSignalSpy operatorChanged(&live, &LiveState::operatorTransitionsChanged);
        const auto set = [&live](const QString &layer, const QVariantMap &change) {
            return live.setOperatorTransition(layer, change);
        };
        const auto shown = [&live](const QString &layer) { return live.property("operatorTransitions").toMap()[layer].toMap(); };
        QCOMPARE(shown("content"), (QVariantMap{{"kind", ""}, {"ms", Transitions{}.content.ms}, {"text", ""}}));
        QCOMPARE(shown("background"), (QVariantMap{{"kind", ""}, {"ms", Transitions{}.background.ms}, {"text", ""}}));

        QVERIFY(set("content", {{"kind", "dip"}}));
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), (std::optional(Transition{TransitionKind::Dip, Transitions{}.content.ms})));
        QVERIFY(set("content", {{"ms", 800}}));
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), (std::optional(Transition{TransitionKind::Dip, 800})));
        QCOMPARE(shown("content"), (QVariantMap{{"kind", "dip"}, {"ms", 800}, {"text", "Dip · 800 ms"}}));

        QVERIFY(set("content", {{"kind", ""}}));
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), std::nullopt);
        QCOMPARE(shown("content"), (QVariantMap{{"kind", ""}, {"ms", 800}, {"text", ""}}));
        QVERIFY(set("content", {{"kind", "fade"}}));   // back on, with the length it had
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), (std::optional(Transition{TransitionKind::Fade, 800})));

        QVERIFY(set("background", {{"kind", "push"}}));
        QCOMPARE(live.operatorTransition(LiveState::Layer::Background), (std::optional(Transition{TransitionKind::Push, Transitions{}.background.ms})));
        const int changes = operatorChanged.count();

        QVERIFY(!set("content", {{"kind", "wipe"}}));
        QVERIFY(!set("content", {{"ms", templatelimits::kMaxTransitionMs + 1}}));
        QVERIFY(!set("props", {{"kind", "cut"}}));
        QVERIFY(set("content", {{"kind", "fade"}}));   // no change
        QCOMPARE(operatorChanged.count(), changes);
        QCOMPARE(live.operatorTransition(LiveState::Layer::Content), (std::optional(Transition{TransitionKind::Fade, 800})));
    }

    // #361: fade_background clears or shows the layer with a fade, whatever its transition. Clear
    // and Show use the layer's transition again.
    void fadeBackgroundFadesWhateverTheTransition()
    {
        const QUuid still = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{still}}.fn());
        QVERIFY(!runCommand(live, "fade_background"));   // no background
        live.setBackground(BackgroundRef::media(still), Transition{});
        QSignalSpy changed(&live, &LiveState::changed);

        QVERIFY(runCommand(live, "fade_background"));
        QVERIFY(live.background().cleared);
        QVERIFY(live.background().forceFade);
        QCOMPARE(live.background().transition, Transition{});   // kept for the next Clear
        QVERIFY(runCommand(live, "fade_background"));
        QVERIFY(!live.background().cleared);
        QVERIFY(live.background().forceFade);
        QCOMPARE(changed.count(), 2);

        live.clearBackground();
        QVERIFY(!live.background().forceFade);
        QVERIFY(runCommand(live, "fade_background"));   // shows it
        QVERIFY(runCommand(live, "fade_background"));   // clears it
        live.showBackground();
        QVERIFY(!live.background().forceFade);
        QVERIFY(runCommand(live, "fade_background"));
        QVERIFY(live.setBackground(BackgroundRef::media(still), Transition{}));   // the same one again shows it
        QVERIFY(!live.background().cleared);
        QVERIFY(!live.background().forceFade);
    }

    // #361: play_pause_background pauses the layer's video until it plays again or another
    // background replaces it.
    void aPausedBackgroundStaysPausedUntilReplaced()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b}}.fn());
        QVERIFY(!runCommand(live, "play_pause_background"));   // no background
        live.setBackground(BackgroundRef::media(a), Transition{});
        QSignalSpy changed(&live, &LiveState::changed);

        QVERIFY(runCommand(live, "play_pause_background"));
        QVERIFY(live.background().paused);
        QCOMPARE(changed.count(), 1);
        live.clearBackground();
        live.showBackground();
        QVERIFY(live.setBackground(BackgroundRef::media(a), Transition{}));
        QVERIFY(live.background().paused);   // clearing, showing and picking it again keep it

        QVERIFY(live.setBackground(BackgroundRef::media(b), Transition{}));
        QVERIFY(!live.background().paused);
        QVERIFY(runCommand(live, "play_pause_background"));
        QVERIFY(runCommand(live, "play_pause_background"));
        QVERIFY(!live.background().paused);
    }

    // #506: mute_background mutes or unmutes the layer's video until another background replaces
    // it. Until the operator chooses, a video that loops is muted and one that plays once is heard,
    // as the background player reports when the video shows.
    void muteBackgroundLastsUntilReplaced()
    {
        const QUuid loops = QUuid::createUuid(), once = QUuid::createUuid();
        LiveState live;
        FakeMedia media{{loops, once}};
        live.setMediaCheck(media.fn());
        QVERIFY(!runCommand(live, "mute_background"));   // no background
        live.setBackground(BackgroundRef::media(loops), Transition{});
        live.backgroundShowing(loops, true);
        QCOMPARE(live.background().muted, std::nullopt);
        QSignalSpy changed(&live, &LiveState::changed);
        const int checks = *media.calls;

        QVERIFY(runCommand(live, "mute_background"));
        QCOMPARE(live.background().muted, std::optional(false));   // it loops, so it was muted
        QCOMPARE(changed.count(), 1);
        QCOMPARE(*media.calls, checks);   // the file isn't checked: it may sit on a sleeping drive
        live.clearBackground();
        live.showBackground();
        QVERIFY(live.setBackground(BackgroundRef::media(loops), Transition{}));
        QCOMPARE(live.background().muted, std::optional(false));   // clearing, showing and picking it again keep it

        QVERIFY(live.setBackground(BackgroundRef::media(once), Transition{}));
        live.backgroundShowing(once, false);
        QCOMPARE(live.background().muted, std::nullopt);
        QVERIFY(runCommand(live, "mute_background"));
        QCOMPARE(live.background().muted, std::optional(true));   // it plays once, so it was heard
        QVERIFY(runCommand(live, "mute_background"));
        QCOMPARE(live.background().muted, std::optional(false));
    }

    // #506: while the layer's next background loads, the speaker button still shows the video on
    // screen. mute_background does nothing until the background shows, so a press is never applied to
    // the next video by mistake.
    void muteBackgroundDoesNothingUntilTheBackgroundShows()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b}}.fn());
        live.setBackground(BackgroundRef::media(a), Transition{});
        QVERIFY(!runCommand(live, "mute_background"));   // not on screen yet
        live.backgroundShowing(a, false);
        live.setBackground(BackgroundRef::media(b), Transition{});
        QVERIFY(!runCommand(live, "mute_background"));
        QCOMPARE(live.background().muted, std::nullopt);
        live.backgroundShowing(b, true);
        QVERIFY(runCommand(live, "mute_background"));
        QCOMPARE(live.background().muted, std::optional(false));
    }

    // #495: when a video set to play once reaches its end, the layer pauses on its last frame. The
    // transport then offers Play, and Play starts the video over.
    void aVideoThatEndsLeavesTheLayerPaused()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b}}.fn());
        live.setBackground(BackgroundRef::media(a), Transition{});
        QSignalSpy changed(&live, &LiveState::changed);

        live.backgroundEnded(b);   // not the layer's: a late report from the one before
        QVERIFY(!live.background().paused);
        QCOMPARE(changed.count(), 0);

        live.backgroundEnded(a);
        QVERIFY(live.background().paused);
        QCOMPARE(changed.count(), 1);
        live.backgroundEnded(a);
        QCOMPARE(changed.count(), 1);

        QVERIFY(runCommand(live, "play_pause_background"));
        QVERIFY(!live.background().paused);
    }

    void clearingAndShowingKeepTheTransition()
    {
        const QUuid still = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{still}}.fn());
        live.setBackground(BackgroundRef::media(still), kFade);
        live.clearBackground();
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(still), true, kFade}));
        live.showBackground();
        BackgroundLayer shown{BackgroundRef::media(still), false, kFade};
        shown.shownAgain = true;
        QCOMPARE(live.background(), shown);
        live.clearAll();
        QCOMPARE(live.background().transition, kFade);
    }

    // #605: the background player can tell a Show from a pick of the background already in the layer.
    void aPickThatUnclearsIsNotAShow()
    {
        const QUuid still = QUuid::createUuid(), other = QUuid::createUuid();
        const QString id = still.toString(QUuid::WithoutBraces);
        Song song = sample();
        song.defaultBackground = BackgroundRef::media(still);
        LiveState live;
        live.setMediaCheck(FakeMedia{{still, other}}.fn());
        QVERIFY(runCommand(live, "set_background", id));
        QVERIFY(!live.background().shownAgain);

        for (const char *show : {"show_background", "fade_background"}) {
            live.clearBackground();
            QVERIFY(runCommand(live, show));
            QVERIFY2(live.background().shownAgain, show);
            QVERIFY(!live.backgroundCleared());
            live.setBackground(BackgroundRef::media(still), kFade);   // not cleared: changes nothing
            QVERIFY2(live.background().shownAgain, show);
            live.clearBackground();
            QVERIFY2(!live.background().shownAgain, show);
            QVERIFY(runCommand(live, "set_background", id));
            QVERIFY2(!live.background().shownAgain, show);
        }

        // Clear All and picking another background both discard an earlier Show.
        live.clearBackground();
        live.showBackground();
        live.clearAll();
        QVERIFY(!live.background().shownAgain);
        live.showBackground();
        QVERIFY(live.setBackground(BackgroundRef::media(other), kFade));
        QVERIFY(!live.background().shownAgain);
        QVERIFY(live.setBackground(BackgroundRef::media(still), kFade));

        live.clearBackground();
        live.show(liveSong(song, {}, templateSet({}), {}), 0);   // the slide has the same background
        QVERIFY(!live.backgroundCleared());
        QVERIFY(!live.background().shownAgain);
    }

    // A slide label (#405) is for the operator, so labelling the live slide changes no output.
    void labellingTheLiveSlideChangesNoOutput()
    {
        const QUuid still = QUuid::createUuid();
        Song song = sample();
        song.id = QUuid::createUuid();
        song.defaultBackground = BackgroundRef::media(still);
        const ServiceItem item = songItem(song);
        const QUuid service = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{still}}.fn());
        live.setService(service, {liveItem(item, song, templateSet({}), {})});
        QVERIFY(live.goToItem(0, 1));
        // The operator took the text off. Going live again would put it back.
        live.clearText();
        const Content content = live.content();
        const BackgroundLayer background = live.background();
        const QList<LiveSlide> slides = live.item().slides;

        const SlideChange label = slideChange({{"label", QVariantMap{{"id", QUuid::createUuid().toString()}, {"name", "Repeat"}}}},
                                              templateSet({}));
        song.groups[1].fitSlideOverrides();
        QCOMPARE(label.edit(song.groups[1].slideOverrides[0]), QString());
        live.setService(service, {liveItem(item, song, templateSet({}), {})});

        QCOMPARE(songSlideFields(live.item(), live.item().slides[1], song.id)["label"].toMap()["name"].toString(), "Repeat");
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(live.textCleared());
        QCOMPARE(live.content(), content);
        QCOMPARE(live.background(), background);
        QCOMPARE(live.item().slides, slides);   // what the audience, stage and livestream outputs draw from
    }

    void aStillSurvivesEverySlideChange()
    {
        const QUuid still = QUuid::createUuid();
        const QList<LiveItem> items = service();
        LiveState live;
        live.setMediaCheck(FakeMedia{{still}}.fn());
        live.setBackground(BackgroundRef::media(still), kFade);
        const BackgroundLayer layer = live.background();
        live.setService(QUuid::createUuid(), items);
        QVERIFY(live.next());
        while (live.next()) {   // through every slide and item
            QCOMPARE(live.background(), layer);
        }
        QVERIFY(live.previous());
        QVERIFY(live.goToItem(1, 2));
        QVERIFY(live.goToSlide(0));
        QVERIFY(live.goToGroupWithHotKey("c"));
        live.clearText();
        Song song = arranged();
        song.id = QUuid::createUuid();
        QVERIFY(live.show(libraryItem(song), 3));
        QVERIFY(live.update(libraryItem(song)));
        live.setService(QUuid::createUuid(), items);
        QCOMPARE(live.background(), layer);
    }

    void noBackgroundIsAnEmptyLayer()
    {
        const QUuid still = QUuid::createUuid();
        FakeMedia media{{still}};
        LiveState live;
        live.setMediaCheck(media.fn());
        live.setBackground(BackgroundRef::media(still), kFade);
        const int checks = *media.calls;
        QVERIFY(live.setBackground({}, Transition{}));
        QCOMPARE(live.background().background.mediaAsset(), QUuid());
        QCOMPARE(live.property("backgroundId").toString(), QString());
        QCOMPARE(*media.calls, checks);   // nothing to check
    }

    // The media library's picker: the live item's template says how the background changes.
    void pickingABackgroundUsesTheLiveTemplatesTransition()
    {
        const QUuid still = QUuid::createUuid();
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.transitions.background = kFade;
        Song song = sample();
        song.defaultTemplate = t.id;
        LiveState live;
        live.setMediaCheck(FakeMedia{{still}}.fn());
        QVERIFY(live.pickBackground(still.toString(QUuid::WithoutBraces)));
        QCOMPARE(live.background().transition, Transitions{}.background);   // nothing live: the default
        live.show(liveSong(song, {}, templateSet({t}), {}), 0);
        QVERIFY(live.pickBackground(""));
        QVERIFY(live.pickBackground(still.toString(QUuid::WithoutBraces)));
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(still), false, kFade}));
        QCOMPARE(live.property("backgroundId").toString(), still.toString(QUuid::WithoutBraces));
    }

    void restoringAMissingBackgroundLeavesNoneAndSaysSo()
    {
        const QUuid gone = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{}.fn());
        QSignalSpy changed(&live, &LiveState::changed);
        QVERIFY(live.restore(libraryItem(sample()), 1, false, BackgroundLayer{BackgroundRef::media(gone), true, kFade}));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(live.slideIndex(), 1);   // the text comes back regardless
        QCOMPARE(live.background().background.mediaAsset(), QUuid());
        QVERIFY(!live.backgroundAlert().isEmpty());
    }

    void aBackgroundThePlayerCantShowGoesBackToWhatItShows()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid(), c = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b, c}}.fn());
        live.setBackground(BackgroundRef::media(a), kFade);
        live.setBackground(BackgroundRef::media(b), kFade);
        live.backgroundFailed(b, {BackgroundRef::media(a), false, kFade}, "it won't decode");
        QCOMPARE(live.background().background.mediaAsset(), a);
        QCOMPARE(live.backgroundAlert(), QStringLiteral("it won't decode"));
        QVERIFY(live.setBackground(BackgroundRef::media(b), kFade));   // asked for again: tried again
        QCOMPARE(live.background().background.mediaAsset(), b);

        live.setBackground(BackgroundRef::media(c), kFade);
        QSignalSpy changed(&live, &LiveState::changed);
        live.backgroundFailed(b, {BackgroundRef::media(a), false, kFade}, "too late");   // the layer has moved on
        QCOMPARE(changed.count(), 0);
        QCOMPARE(live.background().background.mediaAsset(), c);
    }

    // #423. The app does the step because it knows the playlist's files. tst_backgroundstep tests what a
    // step does.
    void theBackgroundStepsPassTheirDirectionOn()
    {
        LiveState live;
        QVERIFY(!runCommand(live, "next_background"));
        QVERIFY(!runCommand(live, "prev_background"));

        QList<SequenceStep> steps;
        bool moves = true;
        live.setStepBackground([&](SequenceStep step) {
            steps << step;
            return moves;
        });
        QVERIFY(runCommand(live, "next_background"));
        moves = false;
        QVERIFY(!runCommand(live, "prev_background"));
        QCOMPARE(steps, (QList{SequenceStep::Next, SequenceStep::Previous}));
    }

    // #377. The app runs the slide timer. tst_slidetimer tests what a press does.
    void playPauseSlidesReachesTheSlideTimer()
    {
        LiveState live;
        QVERIFY(!runCommand(live, "play_pause_slides"));
        int presses = 0;
        bool runs = true;
        live.setToggleSlideTimer([&] {
            ++presses;
            return runs;
        });
        QVERIFY(runCommand(live, "play_pause_slides"));
        runs = false;
        QVERIFY(!runCommand(live, "play_pause_slides"));
        QCOMPARE(presses, 2);
        QCOMPARE(commandTitle("play_pause_slides"), QStringLiteral("Play/Pause Slide Timer"));
    }

    // #574: the background layer remembers the media playlist its file was started from. The last pick
    // sets the playlist, even when the same file is already live.
    void aPickRemembersItsPlaylist()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid(), gone = QUuid::createUuid();
        const QUuid playlist = QUuid::createUuid();
        const QString inPlaylist = playlist.toString(QUuid::WithoutBraces);
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b}}.fn());
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy picked(&live, &LiveState::backgroundPicked);

        QVERIFY(live.pickBackground(a.toString(QUuid::WithoutBraces), inPlaylist));
        QCOMPARE(live.background().playlist, playlist);
        QCOMPARE(changed.count(), 1);
        QVERIFY(live.pickBackground(a.toString(QUuid::WithoutBraces), inPlaylist));   // nothing new
        QCOMPARE(changed.count(), 1);
        QCOMPARE(picked.count(), 2);   // but it was picked
        QVERIFY(live.pickBackground(a.toString(QUuid::WithoutBraces)));   // from All Media
        QVERIFY(live.background().playlist.isNull());
        QCOMPARE(changed.count(), 2);
        QVERIFY(live.pickBackground(a.toString(QUuid::WithoutBraces), inPlaylist));
        QCOMPARE(live.background().playlist, playlist);

        // A refused pick leaves the layer as it was.
        picked.clear();
        QVERIFY(!live.pickBackground(gone.toString(QUuid::WithoutBraces)));
        QCOMPARE(picked.count(), 0);
        QCOMPARE(live.background().background.mediaAsset(), a);
        QCOMPARE(live.background().playlist, playlist);

        QVERIFY(live.pickBackground(b.toString(QUuid::WithoutBraces)));
        QVERIFY(live.background().playlist.isNull());
        QVERIFY(live.pickBackground("", inPlaylist));   // None has no playlist
        QVERIFY(live.background().playlist.isNull());
    }

    // #574: a slide's own background isn't from a playlist, even when it is the file on screen. A slide
    // without a background doesn't change the layer or its playlist.
    void aSlidesOwnBackgroundForgetsThePlaylist()
    {
        const QUuid own = QUuid::createUuid(), other = QUuid::createUuid(), playlist = QUuid::createUuid();
        const QString inPlaylist = playlist.toString(QUuid::WithoutBraces);
        for (const QUuid &picked : {other, own}) {
            LiveState live;
            live.setMediaCheck(FakeMedia{{own, other}}.fn());
            live.setService(QUuid::createUuid(), {songItemOf(sample()), songWithBackground(own)});
            QVERIFY(live.pickBackground(picked.toString(QUuid::WithoutBraces), inPlaylist));
            QVERIFY(live.goToItem(0));
            QCOMPARE(live.background().background.mediaAsset(), picked);
            QCOMPARE(live.background().playlist, playlist);
            QVERIFY(live.goToItem(1));
            QCOMPARE(live.background().background.mediaAsset(), own);
            QVERIFY(live.background().playlist.isNull());
        }
    }

    // #99's acceptance criterion: a motion clicked before a song keeps playing, unrestarted,
    // through every lyric slide of a song with no background of its own.
    void aSlideCarryingNoBackgroundNeverTouchesARunningOne()
    {
        const QUuid motion = QUuid::createUuid();
        FakeMedia media{{motion}};
        LiveState live;
        live.setMediaCheck(media.fn());
        live.setService(QUuid::createUuid(), {mediaItem(motion), songItemOf(sample())});
        QVERIFY(live.goToItem(0));
        const BackgroundLayer layer = live.background();
        QCOMPARE(layer.background.mediaAsset(), motion);
        const int checks = *media.calls;
        while (live.next())
            QCOMPARE(live.background(), layer);
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(*media.calls, checks);   // nothing carried, nothing checked
    }

    // A song's own background goes up with its first slide; the rest carry the same asset,
    // which changes nothing: no restart, no new transition.
    void aSongsBackgroundGoesUpOnceAndStays()
    {
        const QUuid asset = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{asset}}.fn());
        QVERIFY(live.show(songWithBackground(asset), 0));
        const BackgroundLayer layer = live.background();
        QCOMPARE(layer.background.mediaAsset(), asset);
        QSignalSpy changed(&live, &LiveState::changed);
        while (live.next())
            QCOMPARE(live.background(), layer);
        QCOMPARE(changed.count(), 4);   // one per slide, for the text

        live.clearBackground();
        QVERIFY(live.goToSlide(0));   // a slide carrying it brings a cleared one back
        QVERIFY(!live.backgroundCleared());
        QCOMPARE(live.background().transition, layer.transition);
    }

    // Issue #164. A background picked from the media library stays on screen through slides
    // that carry no background, until a slide that carries one replaces it. After the user
    // clears the background, picking it again shows it again.
    void aPickedBackgroundStaysUntilASlideCarriesOne()
    {
        const QUuid picked = QUuid::createUuid(), own = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{picked, own}}.fn());
        live.setService(QUuid::createUuid(), {songItemOf(sample()), songWithBackground(own)});
        QVERIFY(live.goToItem(0));
        QVERIFY(live.pickBackground(picked.toString(QUuid::WithoutBraces)));
        QVERIFY(live.next());
        QCOMPARE(live.background().background.mediaAsset(), picked);

        live.clearBackground();
        QVERIFY(live.pickBackground(picked.toString(QUuid::WithoutBraces)));
        QVERIFY(!live.backgroundCleared());

        while (live.itemIndex() == 0) {
            QCOMPARE(live.background().background.mediaAsset(), picked);
            QVERIFY(live.next());
        }
        QCOMPARE(live.background().background.mediaAsset(), own);
    }

    // A media slide carries no text, so the lyrics on screen stay, cleared or not.
    void aMediaItemLeavesTheTextAlone()
    {
        const QUuid asset = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{asset}}.fn());
        const LiveItem song = songItemOf(sample());
        const LiveItem media = mediaItem(asset);
        live.setService(QUuid::createUuid(), {song, media});
        QVERIFY(!live.heldContent());
        QVERIFY(live.goToItem(1));   // media with nothing on the text layer yet
        QVERIFY(!live.heldContent());
        QVERIFY(live.goToItem(0, 1));
        QVERIFY(!live.heldContent());
        const Content lyric = live.content();
        QVERIFY(live.goToItem(1));
        QCOMPARE(live.background().background.mediaAsset(), asset);
        QCOMPARE(live.content(), lyric);
        QCOMPARE(live.heldContent(), std::optional<Content>(lyric));
        QCOMPARE(live.currentText(), QStringLiteral("Joy to the world"));
        QVERIFY(live.update(media));   // a new rendering of the media item keeps it too
        QCOMPARE(live.content(), lyric);
        QCOMPARE(live.heldContent(), std::optional<Content>(lyric));

        QVERIFY(live.goToItem(0, 1));
        live.clearText();
        QVERIFY(live.goToItem(1));
        QVERIFY(live.textCleared());   // it carries no text to bring back
        QCOMPARE(live.heldContent(), std::optional<Content>(lyric));
        QVERIFY(live.previous());      // a lyric slide does
        QVERIFY(!live.textCleared());
        QVERIFY(!live.heldContent());
        QCOMPARE(live.currentText(), QStringLiteral("And heaven and nature sing"));
    }

    // #128: restoring a media item puts back the held content layer; a slide carrying its own
    // content replaces it, and no slide clears it.
    void restoreKeepsHeldContentForAMediaSlide()
    {
        const QUuid asset = QUuid::createUuid();
        const QUuid service = QUuid::createUuid();
        const LiveItem song = songItemOf(sample());
        const LiveItem media = mediaItem(asset);
        const Content lyric = *song.slides[1].content;

        LiveState live;
        live.setMediaCheck(FakeMedia{{asset}}.fn());
        QVERIFY(live.restore(media, 0, false, BackgroundLayer{BackgroundRef::media(asset), false, {}}, service, lyric));
        QCOMPARE(live.content(), lyric);
        QCOMPARE(live.heldContent(), std::optional<Content>(lyric));
        QCOMPARE(live.currentText(), QStringLiteral("Joy to the world"));
        QVERIFY(!live.textCleared());

        // Reopening the service keeps the held content under the live media item.
        live.setService(service, {song, media});
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.content(), lyric);
        QCOMPARE(live.heldContent(), std::optional<Content>(lyric));

        // Cleared text held under a media item stays cleared while keeping the content layer.
        QVERIFY(live.restore(media, 0, true, BackgroundLayer{BackgroundRef::media(asset), false, {}}, service, lyric));
        QVERIFY(live.textCleared());
        QCOMPARE(live.content(), lyric);
        QCOMPARE(live.heldContent(), std::optional<Content>(lyric));

        // A content-carrying slide replaces any held content passed in.
        QVERIFY(live.restore(song, 2, false, {}, service, lyric));
        Content shown = live.content();
        shown.song.reset();   // only the live layer names its song (#378)
        QCOMPARE(shown, *song.slides[2].content);
        QVERIFY(!live.heldContent());
        QCOMPARE(live.currentText(), QStringLiteral("Let earth receive her King"));

        // With no active slide, content is empty even if held content was passed.
        QVERIFY(live.restore(LiveItem{}, -1, false, {}, {}, lyric));
        QCOMPARE(live.content(), Content());
        QVERIFY(!live.heldContent());
    }

    void mediaItemsAreInNextAndPreviousOrder()
    {
        const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{a, b}}.fn());
        live.setService(QUuid::createUuid(), {mediaItem(a, "Countdown"), songItemOf(sample()), mediaItem(b, "Announcements"),
                                              liveItem(textItem("Welcome", "Welcome!"), std::nullopt, templateSet({}), {})});
        QStringList order;
        QVERIFY(live.next());   // nothing live: Next starts the service
        do {
            order << QStringLiteral("%1:%2").arg(live.itemIndex()).arg(live.slideIndex());
        } while (live.next());
        QCOMPARE(order, (QStringList{"0:0", "1:0", "1:1", "1:2", "1:3", "1:4", "2:0", "3:0"}));
        QCOMPARE(live.background().background.mediaAsset(), b);
        QVERIFY(live.previous());
        QCOMPARE(live.itemIndex(), 2);
        QCOMPARE(live.groupLabel(), QStringLiteral("Announcements"));
        QVERIFY(live.previous());
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.slideIndex(), 4);
        QCOMPARE(live.background().background.mediaAsset(), b);   // the song carries none
    }

    // The service's default fills an empty layer, with the live template's transition, and
    // never replaces one that's up or cleared.
    void theServiceDefaultFillsOnlyAnEmptyLayer()
    {
        const QUuid fallback = QUuid::createUuid(), other = QUuid::createUuid(), own = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{fallback, other, own}}.fn());
        const QUuid service = QUuid::createUuid();
        live.setService(service, {songItemOf(sample()), songWithBackground(own)}, BackgroundRef::media(fallback));
        QCOMPARE(live.background().background.mediaAsset(), QUuid());   // not until a slide goes live
        QVERIFY(live.next());
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(fallback), false, Transitions{}.background}));

        QVERIFY(live.pickBackground(other.toString(QUuid::WithoutBraces)));
        QVERIFY(live.next());
        QCOMPARE(live.background().background.mediaAsset(), other);   // up already: left alone

        QVERIFY(live.pickBackground(""));
        QVERIFY(live.pickBackground(""));
        QCOMPARE(live.background().background.mediaAsset(), QUuid());
        QVERIFY(live.next());
        QCOMPARE(live.background().background.mediaAsset(), fallback);   // empty again: filled

        live.clearBackground();
        QVERIFY(live.next());
        QVERIFY(live.backgroundCleared());   // cleared isn't empty
        QCOMPARE(live.background().background.mediaAsset(), fallback);

        QVERIFY(live.goToItem(1));
        QCOMPARE(live.background().background.mediaAsset(), own);   // a song's own wins

        live.setService(service, live.serviceItems());   // the default taken away
        QVERIFY(live.pickBackground(""));
        QVERIFY(live.goToItem(0));
        QCOMPARE(live.background().background.mediaAsset(), QUuid());
    }

    // #531: the default background goes up with the background transition of the template the
    // slide renders with. So does a background picked while that slide is live.
    void theServiceDefaultTakesTheSlidesOwnTemplatesTransition()
    {
        const QUuid fallback = QUuid::createUuid(), picked = QUuid::createUuid();
        Template own = builtInLyricsTemplate();
        own.id = QUuid::createUuid();
        own.transitions.background = {TransitionKind::Fade, 900};
        Song song = sample();
        song.id = QUuid::createUuid();
        song.groups[0].slideOverrides = {QJsonObject{{"template", own.id.toString(QUuid::WithoutBraces)}}};
        LiveState live;
        live.setMediaCheck(FakeMedia{{fallback, picked}}.fn());
        live.setService(QUuid::createUuid(), {liveItem(songItem(song), song, templateSet({own}), {})},
                        BackgroundRef::media(fallback));
        QVERIFY(live.goToItem(0, 0));
        QCOMPARE(live.background().transition, (Transition{TransitionKind::Fade, 900}));
        QVERIFY(live.pickBackground(picked.toString(QUuid::WithoutBraces)));
        QCOMPARE(live.background().transition, (Transition{TransitionKind::Fade, 900}));
    }

    // PR #127 review: a service default that won't decode isn't tried again on every slide,
    // which would reload the player and flicker the alert, until the default changes.
    void aServiceDefaultThatFailedIsntRetriedOnEveryMove()
    {
        const QUuid broken = QUuid::createUuid(), fixed = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{broken, fixed}}.fn());
        const QUuid service = QUuid::createUuid();
        live.setService(service, {songItemOf(sample()), songItemOf(sample())}, BackgroundRef::media(broken));
        QVERIFY(live.next());
        QCOMPARE(live.background().background.mediaAsset(), broken);
        live.backgroundFailed(broken, {}, "it won't decode");
        QCOMPARE(live.background().background.mediaAsset(), QUuid());

        QVERIFY(live.next());
        QCOMPARE(live.background().background.mediaAsset(), QUuid());
        QCOMPARE(live.backgroundAlert(), QStringLiteral("it won't decode"));
        live.setService(service, live.serviceItems(), BackgroundRef::media(broken));   // an edit to the service
        QVERIFY(live.next());
        QCOMPARE(live.background().background.mediaAsset(), QUuid());

        QVERIFY(live.goToItem(1));   // once per item: the file may be back
        QCOMPARE(live.background().background.mediaAsset(), broken);
        live.backgroundFailed(broken, {}, "it won't decode");

        live.setService(service, live.serviceItems(), BackgroundRef::media(fixed));   // or a new choice
        QVERIFY(live.next());
        QCOMPARE(live.background().background.mediaAsset(), fixed);
        QVERIFY(live.backgroundAlert().isEmpty());
    }

    // A carried background whose file is gone leaves the layer as it was and says so; the
    // text still changes.
    void aMissingCarriedBackgroundKeepsTheLayerAndTheTextChanges()
    {
        const QUuid shown = QUuid::createUuid(), gone = QUuid::createUuid();
        LiveState live;
        live.setMediaCheck(FakeMedia{{shown}}.fn());
        live.setBackground(BackgroundRef::media(shown), kFade);
        QVERIFY(live.show(songWithBackground(gone), 1));
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(shown), false, kFade}));
        QVERIFY(!live.backgroundAlert().isEmpty());
        QCOMPARE(live.currentText(), QStringLiteral("Joy to the world"));
    }

    // Without a library there's nothing to check against: every asset is taken as given.
    void withoutAMediaCheckEveryAssetIsAccepted()
    {
        LiveState live;
        const QUuid id = QUuid::createUuid();
        QVERIFY(live.setBackground(BackgroundRef::media(id), kFade));
        QCOMPARE(live.background().background.mediaAsset(), id);
        QVERIFY(live.checkMedia(id).ok());
    }

    // #83: a song too big to expand leaves what's live alone and says why.
    void anOversizedSongIsRefusedAndLiveStaysPut()
    {
        LiveState live;
        QVERIFY(live.show(libraryItem(sample()), 1));
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy refused(&live, &LiveState::refused);

        QVERIFY(!live.show(libraryItem(repeated(500, 1000))));
        QCOMPARE(refused.count(), 1);
        QVERIFY(refused.at(0).at(0).toString().contains("too many slides to play"));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(live.songTitle(), sample().title);
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.slideCount(), 5);
    }

    void anOversizedRestoreIsRefusedAndLiveStaysPut()
    {
        LiveState live;
        QVERIFY(live.show(libraryItem(sample()), 2));
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy refused(&live, &LiveState::refused);
        QVERIFY(!live.restore(libraryItem(repeated(10'000, 10'000)), 0, true, BackgroundLayer{.cleared = true}, QUuid::createUuid()));
        QCOMPARE(refused.count(), 1);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(live.songTitle(), sample().title);
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(!live.textCleared() && !live.backgroundCleared());
        QVERIFY(live.serviceId().isNull());
    }

    void anOversizedServiceItemHasNoSlidesAndSaysWhy()
    {
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Song;
        const LiveItem l = liveItem(item, repeated(500, 1000), templateSet({}), {});
        QVERIFY(l.slides.isEmpty());
        QVERIFY(l.error.contains("too many slides to play"));
    }

    void anOversizedCustomSequenceIsRefusedBeforeMatching()
    {
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Song;
        item.customSequence = QStringList(100'000, "Verse");
        const LiveItem l = liveItem(item, repeated(1, 1), templateSet({}), {});
        QVERIFY(l.slides.isEmpty());
        QCOMPARE(l.error, QStringLiteral("too many steps in the sequence: 100,000; the limit is 1,000"));
    }

    // #180: currentNotes tracks the active slide, and group-jump works even if a group's first slide is disabled.
    void currentNotesAndGroupJumpWithDisabledFirstSlide()
    {
        Song s = sample();
        s.groups[1].fitSlideOverrides();
        s.groups[1].slideOverrides[0]["enabled"] = false;   // disable Verse 1's first slide
        s.groups[1].slideOverrides[1]["notes"] = QStringLiteral("Modulate up");

        LiveState live;
        QCOMPARE(live.currentNotes(), QString());
        // Slide 0 is Intro, slide 1 is Verse 1's second (only enabled) slide.
        QVERIFY(live.show(libraryItem(s), 1));
        QCOMPARE(live.currentText(), s.groups[1].slides[1]);
        QCOMPARE(live.currentNotes(), QStringLiteral("Modulate up"));

        QVERIFY(live.goToGroupWithHotKey("C"));
        QCOMPARE(live.groupLabel(), QStringLiteral("Chorus"));
        QCOMPARE(live.currentNotes(), QString());

        // Jumping back to V still lands on Verse 1's first enabled slide!
        QVERIFY(live.goToGroupWithHotKey("V"));
        QCOMPARE(live.groupLabel(), QStringLiteral("Verse 1"));
        QCOMPARE(live.currentNotes(), QStringLiteral("Modulate up"));
    }

    // #385: the lower-third layer changes and clears independently of content and background,
    // does not pull in the service default background, and survives crash recovery.
    void theLowerThirdLayerChangesAndClearsIndependently()
    {
        auto lowerThirdItem = [](const QString &title, const QString &body) {
            ServiceItem item = textItem(title, body);
            item.overrides = QJsonObject{{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)}};
            return liveItem(item, std::nullopt, templateSet({}), {});
        };

        const QUuid fallback = QUuid::createUuid();
        const LiveItem lt1 = lowerThirdItem("Speaker", "Pastor Jane Doe");
        const LiveItem lt2 = lowerThirdItem("Host", "Welcome Team");
        const LiveItem song = songItemOf(sample());

        LiveState live;
        live.setMediaCheck(FakeMedia{{fallback}}.fn());
        live.setService(QUuid::createUuid(), {lt1, song, lt2}, BackgroundRef::media(fallback));

        // Taking a lower-third item live first leaves content empty and doesn't pull in the service default background.
        QVERIFY(live.goToItem(0));
        QVERIFY(!live.hasContent());
        QVERIFY(live.hasLowerThird());
        QVERIFY(!live.lowerThirdCleared());
        QCOMPARE(live.lowerThird().regions.value("main").text, QStringLiteral("Pastor Jane Doe"));
        QVERIFY(!live.heldLowerThird());
        QCOMPARE(live.background().background.mediaAsset(), QUuid());

        // Stepping to a song puts lyrics on content and keeps the lower third held above them.
        QVERIFY(live.goToItem(1, 1));
        QVERIFY(live.hasContent());
        QVERIFY(live.hasLowerThird());
        QCOMPARE(live.currentText(), QStringLiteral("Joy to the world"));
        QCOMPARE(live.lowerThird().regions.value("main").text, QStringLiteral("Pastor Jane Doe"));
        QCOMPARE(live.heldLowerThird(), std::optional<Content>(*lt1.slides[0].lowerThird));
        QCOMPARE(live.background().background.mediaAsset(), fallback);

        // Next background preview for a lower-third item doesn't pull in the service default either.
        LiveState preview;
        preview.setMediaCheck(FakeMedia{{fallback}}.fn());
        preview.setService(QUuid::createUuid(), {song, lt1}, BackgroundRef::media(fallback));
        QVERIFY(preview.goToItem(0, int(song.slides.size()) - 1));
        QVERIFY(preview.pickBackground(""));
        QCOMPARE(preview.property("nextBackgroundId").toString(), QString());

        // clear_text clears only content; the lower third stays live.
        QVERIFY(runCommand(live, "clear_text"));
        QVERIFY(live.textCleared());
        QVERIFY(!live.hasContent());
        QVERIFY(live.hasLowerThird());

        // Taking another lower-third item replaces the lower third without bringing back cleared lyrics.
        QVERIFY(live.goToItem(2));
        QVERIFY(live.textCleared());
        QCOMPARE(live.lowerThird().regions.value("main").text, QStringLiteral("Welcome Team"));

        // Stepping back to the song restores lyrics while keeping the second lower third.
        QVERIFY(live.goToItem(1, 2));
        QVERIFY(!live.textCleared());
        QVERIFY(live.hasContent());
        QVERIFY(live.hasLowerThird());

        // clear_lower_third clears only the lower third; lyrics and background stay live.
        QVERIFY(runCommand(live, "clear_lower_third"));
        QVERIFY(live.lowerThirdCleared());
        QVERIFY(!live.hasLowerThird());
        QVERIFY(live.hasContent());
        QVERIFY(!live.backgroundCleared());

        // Taking a lower-third item again un-clears the lower-third layer.
        QVERIFY(live.goToItem(0));
        QVERIFY(!live.lowerThirdCleared());
        QVERIFY(live.hasLowerThird());

        // clear_all clears content, background, and lower third together.
        QVERIFY(runCommand(live, "clear_all"));
        QVERIFY(live.textCleared());
        QVERIFY(live.backgroundCleared());
        QVERIFY(live.lowerThirdCleared());
        QVERIFY(!live.hasContent());
        QVERIFY(!live.hasLowerThird());

        // Switching a live text item's template between Title and LowerThird via update() vacates
        // the old layer and carries visibility over even when the target layer was cleared earlier.
        ServiceItem switching = textItem("Notice", "Coffee in the lobby");
        LiveState switched;
        switched.clearLowerThird();
        QVERIFY(switched.show(liveItem(switching, std::nullopt, templateSet({}), {}), 0));
        QVERIFY(switched.hasContent());
        QVERIFY(!switched.hasLowerThird());
        QVERIFY(switched.lowerThirdCleared());
        switching.overrides = QJsonObject{{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)}};
        QVERIFY(switched.update(liveItem(switching, std::nullopt, templateSet({}), {})));
        QVERIFY(!switched.hasContent());
        QVERIFY(switched.hasLowerThird());
        QVERIFY(!switched.lowerThirdCleared());
        switched.clearText();
        QVERIFY(switched.textCleared());
        switching.overrides = {};
        QVERIFY(switched.update(liveItem(switching, std::nullopt, templateSet({}), {})));
        QVERIFY(switched.hasContent());
        QVERIFY(!switched.textCleared());
        QVERIFY(!switched.hasLowerThird());

        // restore() restores heldLowerThird and lowerThirdCleared.
        LiveState restored;
        QVERIFY(restored.restore(song, 1, false, {}, QUuid::createUuid(), std::nullopt, {},
                                 LiveState::Cover::None, false, *lt1.slides[0].lowerThird, false));
        QVERIFY(restored.hasLowerThird());
        QCOMPARE(restored.lowerThird().regions.value("main").text, QStringLiteral("Pastor Jane Doe"));
        QVERIFY(restored.restore(song, 1, false, {}, QUuid::createUuid(), std::nullopt, {},
                                 LiveState::Cover::None, false, *lt1.slides[0].lowerThird, true));
        QVERIFY(!restored.hasLowerThird());
        QVERIFY(restored.lowerThirdCleared());
    }

    // Each layer names the song it shows, for the song usage report (#378), even under a media item.
    void eachLayerNamesItsSong()
    {
        Song joy = sample();
        joy.id = QUuid::createUuid();
        joy.credits.authors = "Isaac Watts";
        joy.credits.ccliNumber = "24016";
        ServiceItem lower = songItem(joy);
        lower.overrides = {{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)}};
        const ServiceItem media{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Media, .title = "Clouds",
                                .ref = QUuid::createUuid()};
        // A reading also expands into a Song, but it isn't a song.
        const ServiceItem reading{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Scripture, .title = "Psalm 98"};
        const QUuid service = QUuid::createUuid();
        const auto render = [](const ServiceItem &item, const std::optional<Song> &song = {}) {
            return liveItem(item, song, templateSet({}), {});
        };
        const LayerSong fromService{joy.id, service, joy.title, "Isaac Watts", "24016"};

        LiveState live;
        live.setService(service, {render(songItem(joy), joy), render(media), render(textItem("Welcome", "Hello")),
                                  render(lower, joy), render(reading, joy)});
        QVERIFY(!live.content().song);
        live.goToItem(0, 1);
        QCOMPARE(live.content().song, fromService);
        live.goToItem(1);
        QCOMPARE(live.content().song, fromService);
        live.goToItem(2);
        QVERIFY(!live.content().song);
        live.goToItem(3, 1);
        QVERIFY(!live.content().song);
        QCOMPARE(live.lowerThird().song, fromService);
        live.goToItem(4, 1);
        QVERIFY(!live.content().song);

        joy.title = "Joy";   // an edit while it's up
        live.show(libraryItem(joy), 1);
        joy.title = "Joy!";
        QVERIFY(live.update(libraryItem(joy)));
        QCOMPARE(live.content().song, (LayerSong{joy.id, {}, "Joy!", "Isaac Watts", "24016"}));
    }

    // The live service item's time (#562). tst_itemtiming has the cases for going back to an item.
    void anItemsTimeStartsWhenItGoesLive()
    {
        TimedService t;
        QVERIFY(t.live.itemTiming().isNull());
        QVERIFY(t.live.next());   // the first song
        QCOMPARE(t.live.itemTiming().item, t.items[1].id());
        QCOMPARE(t.textAfter(10), QStringLiteral("0:10 / 5:00"));
        t.live.goToItem(3, 6);   // at its last slide
        QCOMPARE(t.textAfter(5), QStringLiteral("0:05"));   // it has no planned length
        t.live.next();
        QCOMPARE(t.textAfter(1), QStringLiteral("0:01 / 2:00"));
        t.live.previous();   // back within a minute
        QCOMPARE(t.textAfter(0), QStringLiteral("0:06"));
    }

    // The crash journal is written from changed(), so the new item's time must be set by then.
    void anItemsTimeIsSetBeforeChanged()
    {
        TimedService t;
        QList<QUuid> seen;
        connect(&t.live, &LiveState::changed, this, [&] { seen << t.live.itemTiming().item; });
        t.live.goToItem(1);
        t.live.goToItem(4);
        QCOMPARE(seen, (QList<QUuid>{t.items[1].id(), t.items[4].id()}));
    }

    void slidesClearsAndCoversLeaveTheItemsTimeAlone()
    {
        TimedService t;
        t.live.setLogo(QUuid::createUuid());
        t.live.goToItem(1);
        const LiveItemTiming started = t.live.itemTiming();
        t.now = t.now.addSecs(90);
        t.live.next();
        t.live.previous();
        t.live.goToSlide(3);
        t.live.clearText();
        t.live.clearAll();
        t.live.goToBlack();
        t.live.goToLogo();
        t.live.goToItem(1, 0);   // clicked again
        QCOMPARE(t.live.itemTiming(), started);
    }

    void somethingFromOutsideTheServiceLeavesTheItemsTimeRunning()
    {
        TimedService t;
        t.live.goToItem(1);
        const LiveItemTiming started = t.live.itemTiming();
        t.now = t.now.addSecs(10);
        t.live.show(libraryItem(sample()), 0);
        QCOMPARE(t.live.itemTiming(), started);
        t.now = t.now.addSecs(200);
        t.live.show(liveItem(textItem("John 3:16", "For God so loved the world"), std::nullopt, templateSet({}), {}), 0);
        QVERIFY(t.live.fromNoService());
        t.now = t.now.addSecs(200);
        t.live.goToItem(1);
        QCOMPARE(t.live.itemTiming(), started);
    }

    void serviceChangesLeaveTheItemsTimeRunning()
    {
        TimedService t;
        t.live.goToItem(1);
        const LiveItemTiming started = t.live.itemTiming();
        t.now = t.now.addSecs(90);
        QList<LiveItem> reordered = t.items;
        reordered.move(1, 4);
        t.live.setService(t.id, reordered, {});
        QCOMPARE(t.live.itemTiming(), started);
        reordered.removeLast();   // removed while live
        t.live.setService(t.id, reordered, {});
        QCOMPARE(t.live.itemTiming(), started);
        t.live.setService(QUuid::createUuid(), service(), {});   // another service opened
        QCOMPARE(t.live.itemTiming(), started);
    }

    void aNewPlannedLengthShowsWithoutRestarting()
    {
        TimedService t;
        t.live.goToItem(1, 2);
        t.now = t.now.addSecs(90);
        t.setPlanned(1, 240);
        t.live.setService(t.id, t.items, {});
        QCOMPARE(t.textAfter(0), QStringLiteral("1:30 / 4:00"));
        QCOMPARE(t.live.slideIndex(), 2);

        t.live.show(libraryItem(sample()), 0);
        t.setPlanned(1, 200);
        t.live.setService(t.id, t.items, {});
        QCOMPARE(t.textAfter(0), QStringLiteral("1:30 / 3:20"));

        // A reload doesn't change what's on screen until the item is taken live again.
        t.setPlanned(1, 100);
        t.live.reloadService(t.id, t.items, {});
        QCOMPARE(t.textAfter(0), QStringLiteral("1:30 / 3:20"));
        t.live.goToItem(1);
        QCOMPARE(t.textAfter(0), QStringLiteral("1:30 / 1:40"));
    }

    // The slide timer (#377) changes nothing on screen, so the live item takes it even when the item can't
    // be shown as it is now, for example because its song is gone.
    void theLiveItemTakesANewSlideTimerEvenWhenHeldBack()
    {
        TimedService t;
        t.live.goToItem(1, 2);
        const auto timer = [&] { return overrides::slideAdvance(t.live.item().source->overrides); };
        const SlideAdvance ten{10, SlideAdvance::Then::StartOver};
        overrides::setSlideAdvance(t.items[1].source->overrides, ten);
        t.live.updateRunSettings(*t.items[1].source);
        QCOMPARE(timer(), ten);

        LiveItem gone = t.items[1];
        gone.song = {};
        gone.slides.clear();
        overrides::setSlideAdvance(gone.source->overrides, std::nullopt);
        gone.source->importSnapshot["lengthSeconds"] = 200;
        QVERIFY(t.live.update(gone));
        QVERIFY(!t.live.heldBack().isEmpty());
        QCOMPARE(t.live.slideIndex(), 2);
        QCOMPARE(timer(), std::nullopt);
        QCOMPARE(t.live.itemTiming().plannedSeconds, 200);   // Planning Center's length comes along
    }

    void aJournalsItemTimeIsRestoredWhenItCanBeRight()
    {
        TimedService t;
        const LiveItemTiming timing{t.items[1].id(), t.now.addSecs(-190), 300};
        QSignalSpy changed(&t.live, &LiveState::changed);
        LiveItemTiming old = timing;
        old.startedAt = t.now.addDays(-2);
        QVERIFY(!t.live.restoreItemTiming(old));
        QVERIFY(!t.live.restoreItemTiming({}));
        QCOMPARE(changed.count(), 0);
        QVERIFY(t.live.restoreItemTiming(timing));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(t.textAfter(0), QStringLiteral("3:10 / 5:00"));
        t.live.goToItem(1);   // the same item again
        QCOMPARE(t.live.itemTiming(), timing);
    }
};

QTEST_GUILESS_MAIN(LiveStateTest)
#include "tst_livestate.moc"

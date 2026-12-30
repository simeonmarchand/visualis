#include "live/slidepictures.h"
#include "presentation/presentationsong.h"
#include "song/songlimits.h"
#include "template/overrides.h"

#include <QtTest>

using namespace visualis;

// Tests which slides an export turns into pictures, their order and their names (#606).
// tst_slideexporter tests the drawing and the files.

namespace {

const QUuid kBoxTemplate = QUuid::createUuid();   // a lyrics template with a fixed text box and a credit line

Group group(const QString &label, const QStringList &slides)
{
    return Group{QUuid::createUuid(), label, {}, slides};
}

// A song with Verse 1 (two slides), Chorus, Verse 2 and an unused Bridge. It plays Verse 1, Chorus, Verse 2,
// Chorus.
Song joy()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy";
    s.groups = {group("Verse 1", {"Joy to the world", "Let earth receive"}), group("Bridge", {"Not played"}),
                group("Chorus", {"And heaven"}), group("Verse 2", {"Joy to the earth"})};
    const auto &g = s.groups;
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {g[0].id, g[2].id, g[3].id, g[2].id}, {}}};
    return s;
}

Song slides(int count)
{
    Song s;
    s.title = "Many";
    QStringList texts;
    for (int i = 0; i < count; ++i)
        texts << QStringLiteral("Slide %1").arg(i + 1);
    s.groups = {group("Verse", texts)};
    return s;
}

ServiceItem item(ServiceItem::Kind kind, const QString &title)
{
    ServiceItem i;
    i.id = QUuid::createUuid();
    i.kind = kind;
    i.title = title;
    return i;
}

RenderedItem rendered(const ServiceItem &i, const std::optional<Song> &song = {}, const TemplateSet &templates = templateSet({}))
{
    return {liveItem(i, song, templates, {}), {}};
}

RenderedItem songItem(const Song &song, const TemplateSet &templates = templateSet({}))
{
    ServiceItem i = item(ServiceItem::Kind::Song, song.title);
    i.ref = song.id;
    return rendered(i, song, templates);
}

SlidePictures pictures(const QList<RenderedItem> &items, const BackgroundRef &background = {})
{
    Service service;
    service.title = "Sunday";
    service.defaultBackground = background;
    for (const RenderedItem &i : items)
        service.items << i.item();
    return servicePictures(service, items);
}

QStringList names(const SlidePictures &p)
{
    QStringList out;
    for (const SlidePicture &s : p.pictures)
        out << s.fileName;
    return out;
}

QStringList texts(const SlidePictures &p)
{
    QStringList out;
    for (const SlidePicture &s : p.pictures)
        out << s.content.regions.value("main").text;
    return out;
}

} // namespace

class SlidePicturesTest : public QObject
{
    Q_OBJECT

private slots:
    void aServiceExportsItsSlidesInPlayingOrder()
    {
        ServiceItem welcome = item(ServiceItem::Kind::Text, "Welcome");
        welcome.body = "Hello";
        ServiceItem special = item(ServiceItem::Kind::Placeholder, "Special music");
        special.importSnapshot = {{"title", "Special music"}};   // from Planning Center, not a deleted song
        const SlidePictures p = pictures({rendered(item(ServiceItem::Kind::Header, "Gathering")), rendered(welcome),
                                          rendered(special), songItem(joy())});
        QCOMPARE(p.title, QString("Sunday"));
        // The header has no number, as on the printed sheet. The placeholder has a number but no picture.
        QCOMPARE(names(p), (QStringList{"1-1 Welcome.png", "3-1 Joy - Verse 1.png", "3-2 Joy - Verse 1.png",
                                        "3-3 Joy - Chorus.png", "3-4 Joy - Verse 2.png", "3-5 Joy - Chorus.png"}));
        QCOMPARE(texts(p), (QStringList{"Hello", "Joy to the world", "Let earth receive", "And heaven",
                                        "Joy to the earth", "And heaven"}));
        QCOMPARE(p.pictures.last().itemTitle, QString("Joy"));
        QCOMPARE(p.pictures.last().itemNumber, 3);
        QCOMPARE(p.pictures.last().slideNumber, 5);
        QVERIFY(p.problems.isEmpty());
    }

    void aSongExportsEachPlayedGroupOnce()
    {
        const Song song = joy();
        const SlidePictures p = songPictures(song, templateSet({}), {});
        QCOMPARE(p.title, QString("Joy"));
        QCOMPARE(names(p), (QStringList{"1 Verse 1.png", "2 Verse 1.png", "3 Chorus.png", "4 Verse 2.png"}));
        QVERIFY(p.uses.contains(song.id));
    }

    // The credit that belongs on the last slide goes on the last picture, even though the song ends on a repeat.
    void aSongsCreditIsOnItsLastPicture()
    {
        Song song = joy();
        song.credits.authors = "Isaac Watts";
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.creditSlides = CreditSlides::Last;
        t.regions << creditRegion(t);
        song.defaultTemplate = t.id;
        const SlidePictures p = songPictures(song, templateSet({t}), {});
        QCOMPARE(p.pictures.size(), 4);
        QVERIFY(p.pictures.last().content.regions.value(kCreditRegionId).text.contains("Isaac Watts"));
        QVERIFY(p.pictures.first().content.regions.value(kCreditRegionId).text.isEmpty());
    }

    void numbersHaveTheDigitsThatTheLargestNeeds_data()
    {
        QTest::addColumn<int>("count");
        QTest::addColumn<QString>("first");
        QTest::addColumn<QString>("last");
        QTest::newRow("9") << 9 << "1 Verse.png" << "9 Verse.png";
        QTest::newRow("10") << 10 << "01 Verse.png" << "10 Verse.png";
        QTest::newRow("120") << 120 << "001 Verse.png" << "120 Verse.png";
    }
    void numbersHaveTheDigitsThatTheLargestNeeds()
    {
        QFETCH(int, count);
        const QStringList made = names(songPictures(slides(count), templateSet({}), {}));
        QTEST(made.first(), "first");
        QTEST(made.last(), "last");
        QVERIFY(std::ranges::is_sorted(made));
    }

    void aServicesNumbersSortAcrossItems()
    {
        QList<RenderedItem> items;
        for (int i = 0; i < 10; ++i)
            items << songItem(slides(i == 4 ? 12 : 1));
        const QStringList made = names(pictures(items));
        QCOMPARE(made.first(), QString("01-01 Many - Verse.png"));
        QCOMPARE(made.last(), QString("10-01 Many - Verse.png"));
        QVERIFY(std::ranges::is_sorted(made));
    }

    void disabledSlidesAreLeftOut()
    {
        Song song = joy();
        QJsonObject off;
        overrides::setSlideEnabled(off, false);
        song.groups[0].slideOverrides = {off};
        QCOMPARE(texts(songPictures(song, templateSet({}), {})),
                 (QStringList{"Let earth receive", "And heaven", "Joy to the earth"}));
    }

    void aSlideWithoutABackgroundTakesTheServicesDefault()
    {
        const BackgroundRef blue = BackgroundRef::solid("#0000FF"), red = BackgroundRef::solid("#FF0000");
        Song own = slides(1);
        own.defaultBackground = red;
        const SlidePictures p = pictures({songItem(own), songItem(slides(1))}, blue);
        QCOMPARE(p.pictures[0].background, red);
        QCOMPARE(p.pictures[1].background, blue);
        QCOMPARE(songPictures(own, templateSet({}), {}).pictures[0].background, red);
        QVERIFY(songPictures(slides(1), templateSet({}), {}).pictures[0].background.isNull());
    }

    void aMediaItemGivesOnePicture()
    {
        ServiceItem video = item(ServiceItem::Kind::Media, "Countdown");
        video.ref = QUuid::createUuid();
        const SlidePictures p = pictures({rendered(video), rendered(item(ServiceItem::Kind::Media, "Not linked"))});
        QCOMPARE(names(p), QStringList{"1-1 Countdown.png"});
        QCOMPARE(p.pictures[0].background, BackgroundRef::media(video.ref));
        QVERIFY(p.pictures[0].content.regions.isEmpty());
    }

    void aLowerThirdGivesItsText()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.kind = TemplateKind::LowerThird;
        Song song = slides(1);
        song.defaultTemplate = t.id;
        const SlidePictures p = pictures({songItem(song, templateSet({t}))});
        QCOMPARE(texts(p), QStringList{"Slide 1"});
    }

    // As live: a lower third shows over whatever is up, so the service's default isn't for it.
    void aLowerThirdDoesntTakeTheServicesDefaultBackground()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.kind = TemplateKind::LowerThird;
        Song song = slides(1);
        song.defaultTemplate = t.id;
        const BackgroundRef blue = BackgroundRef::solid("#0000FF"), red = BackgroundRef::solid("#FF0000");
        QVERIFY(pictures({songItem(song, templateSet({t}))}, blue).pictures[0].background.isNull());
        song.defaultBackground = red;
        QCOMPARE(pictures({songItem(song, templateSet({t}))}, blue).pictures[0].background, red);
    }

    void aDeckGivesItsPictures()
    {
        Presentation deck;
        deck.slides = {{"aa", "aa/aa.png", {}, {}}, {"bb", "bb/bb.png", {}, {}}};
        ServiceItem i = item(ServiceItem::Kind::Presentation, "Sermon");
        const LiveItem live = liveItem(i, presentationSong(i, deck, "/library/media"), templateSet({}), {});
        const SlidePictures p = itemPictures(live);
        QCOMPARE(p.title, QString("Sermon"));
        QCOMPARE(names(p), (QStringList{"1 Sermon.png", "2 Sermon.png"}));
        QCOMPARE(names(pictures({{live, {}}})), (QStringList{"1-1 Sermon.png", "1-2 Sermon.png"}));
        QCOMPARE(p.pictures[1].content.image, live.slides[1].content->image);
    }

    // The slide's file record is damaged. The slide keeps its place, as it does live.
    void aDeckSlideWithNoPictureIsAProblem()
    {
        Presentation deck;
        deck.slides = {{"aa", "../outside.png", {}, {}}};
        ServiceItem i = item(ServiceItem::Kind::Presentation, "Sermon");
        const LiveItem live = liveItem(i, presentationSong(i, deck, "/library/media"), templateSet({}), {});
        QCOMPARE(itemPictures(live).pictures.size(), 1);
        QCOMPARE(itemPictures(live).problems, QStringList{"Sermon, slide 1: its picture is missing"});
        QCOMPARE(pictures({{live, {}}}).problems, QStringList{"1. Sermon, slide 1: its picture is missing"});
    }

    // This lets the report name an item whose edits aren't saved yet.
    void theSongsAndTemplatesInThePicturesAreListed()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        Song song = joy();
        song.defaultTemplate = t.id;
        QVERIFY(songPictures(song, templateSet({t}), {}).uses.contains(t.id));
        const SlidePictures p = pictures({songItem(song, templateSet({t}))});
        QVERIFY(p.uses.contains(song.id) && p.uses.contains(t.id));
    }

    void aGroupWithNoLabelIsNamedForItsItem()
    {
        Song song = slides(1);
        song.groups[0].label.clear();
        QCOMPARE(names(songPictures(song, templateSet({}), {})), QStringList{"1 Many.png"});
        QCOMPARE(names(pictures({songItem(song)})), QStringList{"1-1 Many.png"});
    }

    void namesHoldNothingAFileNameCant()
    {
        Song slash = slides(1), colon = slides(1);
        slash.title = "Glory/Praise";
        colon.title = "Glory:Praise";
        QCOMPARE(names(pictures({songItem(slash), songItem(colon)})),
                 (QStringList{"1-1 Glory-Praise - Verse.png", "2-1 Glory-Praise - Verse.png"}));
    }

    // A song in the Planning Center plan that isn't linked to a library song.
    void aPlannedSongThatIsntLinkedIsAProblem()
    {
        ServiceItem planned = item(ServiceItem::Kind::Placeholder, "From the plan");
        planned.importSnapshot = {{"itemType", "song"}, {"song", QJsonObject{{"id", "7"}, {"title", "From the plan"}}}};
        // Planning Center marks this item as a song but has no song details for it (#623).
        ServiceItem noDetails = item(ServiceItem::Kind::Placeholder, "Special music");
        noDetails.importSnapshot = {{"itemType", "song"}, {"title", "Special music"}};
        const SlidePictures p = pictures({rendered(planned), rendered(noDetails), songItem(joy())});
        QCOMPARE(p.pictures.size(), 5);
        QCOMPARE(p.problems, (QStringList{"1. From the plan: it isn't in the library",
                                          "2. Special music: it isn't in the library"}));
    }

    // A linked song that shows no words is a problem (#633). A song with one blank slide among others isn't.
    // A song that shows a background set on a slide or its group isn't either, because it can be an instrumental.
    void aSongWithNoLyricsIsAProblem_data()
    {
        QTest::addColumn<Song>("song");
        QTest::addColumn<bool>("problem");
        const BackgroundRef sky = BackgroundRef::media(QUuid::createUuid());
        Song blank;
        blank.title = "Joy";
        blank.groups = {group("Intro", {QString()}), group("Verse 1", {" \n", QString()}), group("Tag", {})};

        QTest::newRow("words") << joy() << false;
        Song noGroups;
        noGroups.title = "Joy";
        QTest::newRow("no groups") << noGroups << true;
        Song noSteps = joy();
        noSteps.arrangements[0].sequence.clear();
        QTest::newRow("an empty arrangement") << noSteps << true;
        QTest::newRow("only blank slides") << blank << true;
        Song intro = joy();
        intro.groups << group("Intro", {QString()});
        intro.arrangements[0].sequence.prepend(intro.groups.last().id);
        QTest::newRow("a blank slide among others") << intro << false;
        Song unplayed = joy();
        unplayed.groups << group("Intro", {QString()});
        unplayed.arrangements[0].sequence = {unplayed.groups.last().id};
        QTest::newRow("words only in a group that doesn't play") << unplayed << true;

        Song disabled = blank;
        disabled.groups << group("Chorus", {"And heaven"});
        overrides::setSlideEnabled(disabled.groups.last().slideOverrides.emplaceBack(), false);
        QTest::newRow("words only on a disabled slide") << disabled << true;
        overrides::setBackground(disabled.groups.last().slideOverrides[0], sky);
        QTest::newRow("a background only on a disabled slide") << disabled << true;

        Song pictured = blank;
        overrides::setBackground(pictured.groups[0].slideOverrides.emplaceBack(), sky);
        QTest::newRow("a slide's background") << pictured << false;
        pictured = blank;
        pictured.groups[1].defaultBackground = sky;
        QTest::newRow("a group's background") << pictured << false;
        pictured = blank;
        pictured.defaultBackground = sky;
        QTest::newRow("the song's background") << pictured << true;

        // Every song in the template shows its background, fixed text and credit line.
        blank.defaultTemplate = kBoxTemplate;
        blank.credits.authors = "Isaac Watts";
        QTest::newRow("only what the template adds") << blank << true;
        overrides::setRegionText(blank.groups[0].slideOverrides.emplaceBack(), "box", "Please stand");
        QTest::newRow("a slide's own text for a box") << blank << false;
        overrides::setRegionText(blank.groups[0].slideOverrides[0], "box", " ");
        QTest::newRow("a box that the slide leaves blank") << blank << true;
        overrides::setRegionText(blank.groups[0].slideOverrides[0], "gone", "Please stand");
        QTest::newRow("text for a box that the template lost") << blank << true;
    }

    void aSongWithNoLyricsIsAProblem()
    {
        QFETCH(Song, song);
        QFETCH(bool, problem);
        Template box = builtInLyricsTemplate();
        box.id = kBoxTemplate;
        box.background = BackgroundRef::media(QUuid::createUuid());
        box.regions << TextRegion{.id = "box", .source = RegionSource::FixedText, .text = "Grace Church"} << creditRegion(box);
        // A song with no words is still a problem when it shows the service's default background.
        const SlidePictures p = pictures({songItem(song, templateSet({box}))}, BackgroundRef::media(QUuid::createUuid()));
        QCOMPARE(p.problems, problem ? QStringList{"1. Joy: it has no lyrics to show"} : QStringList());
    }

    // A background on the service item hides the slide's own picture, so that picture doesn't count.
    void aBackgroundOnTheServiceItemDoesntMakeUpForTheLyrics()
    {
        Song song;
        song.groups = {group("Intro", {QString()})};
        ServiceItem prelude = item(ServiceItem::Kind::Song, "Prelude");
        overrides::setBackground(prelude.overrides, BackgroundRef::media(QUuid::createUuid()));
        const QStringList problem{"1. Prelude: it has no lyrics to show"};
        QCOMPARE(pictures({rendered(prelude, song)}).problems, problem);
        overrides::setBackground(song.groups[0].slideOverrides.emplaceBack(), BackgroundRef::media(QUuid::createUuid()));
        QCOMPARE(pictures({rendered(prelude, song)}).problems, problem);
        prelude.overrides = {};
        QCOMPARE(pictures({rendered(prelude, song)}).problems, QStringList());
    }

    // The plan's order for the day can leave out every group with lyrics. To test that, the song needs its own
    // Intro, because an order with none of the song's groups isn't used.
    void aPlansOrderWithNoLyricsIsAProblem()
    {
        ServiceItem planned = item(ServiceItem::Kind::Song, "Joy");
        planned.customSequence = {"Intro", "Ending"};
        Song song = joy();
        song.groups << group("Intro", {QString()});
        const SlidePictures p = pictures({rendered(planned, song)});
        QCOMPARE(texts(p), (QStringList{QString(), QString()}));
        QCOMPARE(p.problems, QStringList{"1. Joy: it has no lyrics to show"});
    }

    // "Leave as a blank slide" turns a planned song into this item.
    void anItemLeftBlankIsntAProblem()
    {
        const SlidePictures p = pictures({rendered(item(ServiceItem::Kind::Text, "Special music"))});
        QCOMPARE(p.pictures.size(), 1);
        QCOMPARE(p.problems, QStringList());
    }

    void aReadingCutShortIsAProblem()
    {
        RenderedItem reading = rendered(item(ServiceItem::Kind::Scripture, "John 3"), slides(1));
        reading.expansion.song = slides(1);
        reading.expansion.warnings = {"NASB isn't installed, so BSB shows.", "Only the first 400 verses show."};
        reading.expansion.leftOut = {"Only the first 400 verses show."};
        const SlidePictures p = pictures({reading});
        QCOMPARE(p.pictures.size(), 1);
        QCOMPARE(p.problems, QStringList{"1. John 3: Only the first 400 verses show."});
    }

    void aMediaItemWithNoFileIsAProblem()
    {
        QCOMPARE(pictures({rendered(item(ServiceItem::Kind::Media, "Countdown"))}).problems,
                 QStringList{"1. Countdown: it has no file yet"});
    }

    void anItemThatCantShowIsAProblem()
    {
        ServiceItem gone = item(ServiceItem::Kind::Song, "Deleted song");
        gone.ref = QUuid::createUuid();
        RenderedItem reading = rendered(item(ServiceItem::Kind::Scripture, "John 99"));
        reading.expansion.warnings = {"John has no such chapter"};
        Song large = slides(songlimits::kSlidesPerGroup + 1);
        const SlidePictures p = pictures({rendered(gone), reading, songItem(large)});
        QVERIFY(p.pictures.isEmpty());
        QCOMPARE(p.problems.size(), 3);
        QCOMPARE(p.problems[0], QString("1. Deleted song: it isn't in the library"));
        QCOMPARE(p.problems[1], QString("2. John 99: John has no such chapter"));
        QVERIFY(p.problems[2].startsWith("3. Many: "));
        QCOMPARE(songPictures(large, templateSet({}), {}).problems.size(), 1);
    }
};

QTEST_APPLESS_MAIN(SlidePicturesTest)
#include "tst_slidepictures.moc"

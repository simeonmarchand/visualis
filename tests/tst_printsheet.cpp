#include "print/printsheet.h"
#include "scripture/itempassage.h"
#include "song/songlimits.h"
#include "template/overrides.h"
#include "template/template.h"

#include <QtTest>

using namespace visualis;

// Tests what goes on paper for a service and for a song (#432). tst_printer tests the PDF.

namespace {

Group group(const QString &label, const QStringList &slides)
{
    return Group{QUuid::createUuid(), label, {}, slides};
}

// A song with Verse 1, Chorus and Verse 2 in display order. It plays Verse 1, Chorus, Verse 2, Chorus.
Song joy()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy";
    s.groups = {group("Verse 1", {"Joy to the world", "Let earth receive"}),
                group("Chorus", {"And heaven and nature sing"}),
                group("Verse 2", {"Joy to the earth"})};
    const auto &g = s.groups;
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {g[0].id, g[1].id, g[2].id, g[1].id}, {}}};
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

// A shortened John 3:16-18 (KJV, public domain), in each translation the test asks for.
struct John3 : VerseSource {
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override
    {
        const auto v = [&](int n, const QString &text) { return Verse{"JHN", 3, n, n, false, text, text, false}; };
        const QString suffix = translation == "KJV" ? QString() : ' ' + translation;
        if (ranges.first().startChapter != 3)
            return {{}, "John has no such chapter"};
        if (!ranges.first().startVerse) {   // the whole chapter: longer than a reading can be
            PassageResult whole{Passage{translation, ranges, {}}, {}};
            for (int n = 1; n <= kMaxScriptureVerses + 1; ++n)
                whole.passage.verses << v(n, "word");
            return whole;
        }
        return {Passage{translation, ranges,
                        {v(16, "For God so loved the world, that he gave" + suffix), v(17, "For God sent" + suffix)}},
                {}};
    }
};

// A service and its items as ServiceList renders them.
struct TestService {
    Service service;
    QList<RenderedItem> items;
    MediaSnapshot media;
    QString license;
    QString notice = " <notice> & \"more\"";   // each translation's attribution, after its abbreviation

    TestService()
    {
        service.title = "Sunday Morning";
        service.date = QDate(2026, 12, 27);
    }

    void add(const ServiceItem &i, const std::optional<Song> &song = {}, const ScriptureExpansion &reading = {})
    {
        service.items << i;
        items << RenderedItem{liveItem(i, song, templateSet({}), license), reading};
    }

    void addSong(const Song &song, const std::function<void(ServiceItem &)> &edit = {})
    {
        ServiceItem i = item(ServiceItem::Kind::Song, song.title);
        i.ref = song.id;
        if (edit)
            edit(i);
        add(i, song);
    }

    void addReading(const QString &title, const QString &reference, const QStringList &translations = {"KJV"},
                    PassageLayout layout = PassageLayout::Single)
    {
        ServiceItem i = item(ServiceItem::Kind::Scripture, title);
        i.body = reference;
        QList<QList<ScriptureTranslation>> shown;
        for (const QString &t : translations)
            shown << QList<ScriptureTranslation>{{t, t + notice}};
        John3 source;
        // A slide holds two lines of twenty characters, so a long verse is cut across slides.
        const BudgetTextMeasure measure(20, 2, 0.1);
        RegionStyle style;
        style.maxSize = style.minSize = 0.1;
        ScriptureOptions options;
        options.secondColumn = true;
        const ScriptureExpansion e = expandScripture(i, source, shown, layout, options, style, measure);
        add(i, e.song, e);
    }

    PrintSheet sheet(bool withWords = false) const { return servicePrintSheet(service, items, media, withWords); }
};

QStringList details(const PrintSheet &sheet)
{
    QStringList out;
    for (const PrintRow &row : sheet.rows)
        out << row.detail;
    return out;
}

} // namespace

class PrintSheetTest : public QObject
{
    Q_OBJECT

private slots:
    void aServiceHasItsTitleDateAndOrder()
    {
        TestService s;
        s.add(item(ServiceItem::Kind::Placeholder, "Doors"));
        s.add(item(ServiceItem::Kind::Header, "Worship"));
        s.addSong(joy());
        s.add(item(ServiceItem::Kind::Text, "Welcome"));

        const PrintSheet sheet = s.sheet();
        QCOMPARE(sheet.title, "Sunday Morning");
        QCOMPARE(sheet.subtitle, "Sunday, 27 December 2026");
        QCOMPARE(sheet.rows, (QList<PrintRow>{{false, 1, "Doors", {}, {}},
                                              {true, 0, "Worship", {}, {}},
                                              {false, 2, "Joy", "Verse 1, Chorus, Verse 2, Chorus", {}},
                                              {false, 3, "Welcome", {}, {}}}));
        QVERIFY(sheet.words.isEmpty());
    }

    void anEmptyServiceWithNoDatePrintsItsTitle()
    {
        TestService s;
        s.service.date = {};
        QCOMPARE(s.sheet(true), (PrintSheet{.title = "Sunday Morning"}));
    }

    void plannedLengthsAreListedAndAddedUp()
    {
        TestService s;
        QCOMPARE(s.sheet().total, QString());
        ServiceItem planned = item(ServiceItem::Kind::Placeholder, "Welcome");
        planned.importSnapshot = {{"lengthSeconds", 300}};
        s.add(planned);
        ServiceItem own = item(ServiceItem::Kind::Text, "Sermon");
        overrides::setOwnPlannedSeconds(own.overrides, 3600);
        s.add(own);
        s.add(item(ServiceItem::Kind::Text, "Unplanned"));

        const PrintSheet sheet = s.sheet();
        QCOMPARE(sheet.rows[0].length, "5:00");
        QCOMPARE(sheet.rows[1].length, "1:00:00");
        QCOMPARE(sheet.rows[2].length, QString());
        QCOMPARE(sheet.total, "1:05:00");
    }

    void aSongsDetailIsTheOrderItPlaysTodayAndItsKey()
    {
        TestService s;
        const Song song = joy();
        s.addSong(song, [](ServiceItem &i) {
            i.customSequence = {"Intro", "Chorus", "Verse 1", "Chorus"};
            i.importSnapshot = {{"key", "G"}};
        });
        Song other = joy();
        other.arrangements << Arrangement{QUuid::createUuid(), "Short", {other.groups[2].id}, {}};
        s.addSong(other, [&](ServiceItem &i) { i.arrangement = other.arrangements[1].id; });
        Song disabled = joy();
        overrides::setSlideEnabled(disabled.groups[1].slideOverrides.emplaceBack(), false);   // the Chorus's only slide
        s.addSong(disabled);

        QCOMPARE(details(s.sheet()), (QStringList{"Intro, Chorus, Verse 1, Chorus · Key: G", "Verse 2",
                                                  "Verse 1, Verse 2"}));
    }

    void aStepWithNoLabelIsCalledSlides()
    {
        TestService s;
        Song song = joy();
        song.groups[1].label.clear();
        s.addSong(song);
        for (Group &g : song.groups)
            g.label.clear();
        s.addSong(song);
        QCOMPARE(details(s.sheet()), (QStringList{"Verse 1, Slides, Verse 2, Slides", QString()}));
    }

    void aReadingsDetailIsItsReferenceAndTranslation()
    {
        TestService s;
        s.addReading("John 3:16-17", "Jn 3:16-17");
        s.addReading("Scripture Reading: John 3:16-17", "John 3:16–17");
        s.addReading("God's love", "jn 3:16-17", {"KJV", "WEB"}, PassageLayout::Alternating);
        s.addReading("John 3:1", "John 3:16-17");
        ServiceItem unread = item(ServiceItem::Kind::Scripture, "Reading");
        s.add(unread);
        QCOMPARE(details(s.sheet()),
                 (QStringList{"KJV", "KJV", "John 3:16–17 · KJV", "John 3:16–17 · KJV", QString()}));
    }

    void presentationsCountSlidesAndMediaHasItsRunningTime()
    {
        TestService s;
        Song deck;
        deck.title = "Sermon";
        deck.groups = {group({}, {QString(), QString()})};
        s.add(item(ServiceItem::Kind::Presentation, "Sermon"), deck);
        deck.groups = {group({}, {QString()})};
        s.add(item(ServiceItem::Kind::Presentation, "Notice"), deck);
        s.add(item(ServiceItem::Kind::Presentation, "Deleted"));
        for (const auto &[kind, ms] : {std::pair(MediaAsset::Kind::Video, 90'000), std::pair(MediaAsset::Kind::Image, 0)}) {
            MediaAsset asset;
            asset.id = QUuid::createUuid();
            asset.kind = kind;
            asset.durationMs = ms;
            s.media.assets.insert(asset.id, asset);
            ServiceItem media = item(ServiceItem::Kind::Media, "Bumper");
            media.ref = asset.id;
            s.add(media);
        }
        QCOMPARE(details(s.sheet()), (QStringList{"2 slides", "1 slide", QString(), "1:30", QString()}));
    }

    void itemsWithNothingToShowAreListedByTitle()
    {
        TestService s;
        s.add(item(ServiceItem::Kind::Song, "Deleted song"));   // its song isn't in the library
        s.add(item(ServiceItem::Kind::Placeholder, "Offering"));
        const PrintSheet sheet = s.sheet(true);
        QCOMPARE(sheet.rows, (QList<PrintRow>{{false, 1, "Deleted song", {}, {}}, {false, 2, "Offering", {}, {}}}));
        QVERIFY(sheet.words.isEmpty());
    }

    void aSongsWordsPrintEachGroupOnceUnderItsOrder()
    {
        TestService s;
        s.addSong(joy());
        const PrintSheet sheet = s.sheet(true);
        QCOMPARE(sheet.rows.size(), 1);
        QCOMPARE(sheet.words, (QList<PrintWords>{{"Joy",
                                                  "Order: Verse 1, Chorus, Verse 2, Chorus",
                                                  {{"Verse 1", "Joy to the world\nLet earth receive"},
                                                   {"Chorus", "And heaven and nature sing"},
                                                   {"Verse 2", "Joy to the earth"}},
                                                  {},
                                                  {}}}));
    }

    // This Planning Center order starts with an Intro, which has no words, and leaves out Verse 2.
    void aServicePrintsOnlyTheGroupsItsOrderPlays()
    {
        TestService s;
        s.addSong(joy(), [](ServiceItem &i) { i.customSequence = {"Intro", "Chorus", "Verse 1", "Chorus"}; });
        const PrintWords words = s.sheet(true).words.value(0);
        QCOMPARE(words.detail, "Order: Intro, Chorus, Verse 1, Chorus");
        QCOMPARE(words.blocks, (QList<PrintBlock>{{"Chorus", "And heaven and nature sing"},
                                                  {"Verse 1", "Joy to the world\nLet earth receive"}}));
        QVERIFY(words.notPlayed.isEmpty());
    }

    void groupsWithTheSameLabelBothPrint()
    {
        TestService s;
        Song song = joy();
        song.groups[2].label = "Verse 1";
        s.addSong(song);
        QCOMPARE(s.sheet(true).words.value(0).blocks,
                 (QList<PrintBlock>{{"Verse 1", "Joy to the world\nLet earth receive"},
                                    {"Chorus", "And heaven and nature sing"},
                                    {"Verse 1", "Joy to the earth"}}));
    }

    // A group has a label only if the order names it, so a reader can match the label to the order.
    void aGroupWithNoLabelIsCalledSlidesOnlyBesideLabelledGroups()
    {
        TestService s;
        Song song = joy();
        song.groups[1].label.clear();
        s.addSong(song);
        for (Group &g : song.groups)
            g.label.clear();
        s.addSong(song);
        const QList<PrintWords> words = s.sheet(true).words;
        QCOMPARE(words.value(0).blocks.value(1), (PrintBlock{"Slides", "And heaven and nature sing"}));
        QCOMPARE(words.value(1).detail, QString());
        QCOMPARE(words.value(1).blocks.value(1), (PrintBlock{{}, "And heaven and nature sing"}));
    }

    void disabledAndBlankSlidesDontPrint()
    {
        TestService s;
        Song song = joy();
        song.groups[0].fitSlideOverrides();
        overrides::setSlideEnabled(song.groups[0].slideOverrides[0], false);
        overrides::setSlideEnabled(song.groups[1].slideOverrides.emplaceBack(), false);
        song.groups[2].slides = {"Joy to the earth\n", " ", "The Saviour reigns"};
        s.addSong(song);
        QCOMPARE(s.sheet(true).words.value(0).blocks,
                 (QList<PrintBlock>{{"Verse 1", "Let earth receive"}, {"Verse 2", "Joy to the earth\nThe Saviour reigns"}}));
    }

    // Such a box often has the song's second language (#504). The template's own text isn't the song's.
    void aSlidesOwnTextInAddedBoxesFollowsItsLyric()
    {
        Template bilingual = builtInLyricsTemplate();
        bilingual.id = QUuid::createUuid();
        const auto addBox = [](Template &t, const QString &text, const QRectF &frame) {
            TextRegion box = newRegion(t, RegionSource::FixedText);
            box.id = QStringLiteral("box%1").arg(t.regions.size());
            box.text = text;
            box.style.frame = frame;
            t.regions << box;
            return box.id;
        };
        const QString last = addBox(bilingual, "SERIES TITLE", {0.1, 0.9, 0.8, 0.05});
        const QString right = addBox(bilingual, "", {0.5, 0.7, 0.4, 0.1});
        const QString left = addBox(bilingual, "", {0.1, 0.7, 0.4, 0.1});
        Template other = builtInLyricsTemplate();
        other.id = QUuid::createUuid();
        const QString otherBox = addBox(other, "", {0.1, 0.8, 0.8, 0.1});
        const TemplateSet templates = templateSet({bilingual, other});

        Song song = joy();
        song.defaultTemplate = bilingual.id;
        song.arrangements[0].sequence = {song.groups[0].id, song.groups[1].id};   // not Verse 2
        for (Group &g : song.groups)
            g.fitSlideOverrides();
        const auto own = [](QJsonObject &slide, const QString &box, const QString &text) {
            QCOMPARE(overrides::setRegionText(slide, box, text), QString());
        };
        QList<QJsonObject> &verse1 = song.groups[0].slideOverrides;
        own(verse1[0], last, "third");
        own(verse1[0], right, "second");
        own(verse1[0], left, "Al mundo gozo\nllegó");
        own(verse1[0], otherBox + "x", "not in its template");
        own(verse1[1], left, "abajo");
        own(verse1[1], right, "arriba");
        // This slide moves its left box below the right one.
        QJsonObject regions = verse1[1].value("regions").toObject(), moved = regions.value(left).toObject();
        moved["frame"] = QJsonObject{{"y", 0.8}};
        regions[left] = moved;
        verse1[1]["regions"] = regions;
        own(verse1[1], last, "  ");
        own(song.groups[1].slideOverrides[0], left, "hidden");
        overrides::setSlideEnabled(song.groups[1].slideOverrides[0], false);
        song.groups[2].slideOverrides[0] = {{"template", other.id.toString(QUuid::WithoutBraces)}};
        own(song.groups[2].slideOverrides[0], otherBox, "La tierra");

        const PrintWords words = songPrintSheet(liveSong(song, {}, templates, {}), templates).words.value(0);
        const QString verse = "Joy to the world\nAl mundo gozo\nllegó\nsecond\nthird\nLet earth receive\narriba\nabajo";
        QCOMPARE(words.blocks, (QList<PrintBlock>{{"Verse 1", verse}}));
        QCOMPARE(words.notPlayed, (QList<PrintBlock>{{"Verse 2", "Joy to the earth\nLa tierra"}}));

        TestService s;
        ServiceItem i = item(ServiceItem::Kind::Song, song.title);
        s.service.items << i;
        s.items << RenderedItem{liveItem(i, song, templates, {}), {}};
        QCOMPARE(s.sheet(true).words.value(0).blocks, (QList<PrintBlock>{{"Verse 1", verse}}));
    }

    void aSongWithNoWordsHasNoWordsSection()
    {
        TestService s;
        Song song = joy();
        song.groups = {group("Intro", {QString()})};
        song.arrangements.clear();
        song.credits.authors = "Isaac Watts";
        s.addSong(song);
        const PrintSheet sheet = s.sheet(true);
        QCOMPARE(sheet.rows.value(0).detail, "Intro");
        QVERIFY(sheet.words.isEmpty());
    }

    void aSongsCreditsEndItsWords()
    {
        TestService s;
        s.license = "7654321";
        Song song = joy();
        song.credits.authors = "Isaac Watts";
        song.credits.copyright = "Public Domain";
        song.credits.ccliNumber = "24016";
        s.addSong(song);
        s.license.clear();
        s.addSong(song);
        const QList<PrintWords> words = s.sheet(true).words;
        QCOMPARE(words.value(0).credits,
                 (QStringList{"Joy — Isaac Watts", "Public Domain", "CCLI Song # 24016 · CCLI License # 7654321"}));
        QCOMPARE(words.value(1).credits.value(2), "CCLI Song # 24016");
    }

    // The slide cuts verse 16 in two. The printed verse is whole.
    void aReadingsWordsAreItsVersesAndAttribution()
    {
        TestService s;
        s.addReading("God's love", "John 3:16-17");
        QVERIFY(s.items[0].live.slides.size() > 1);
        QCOMPARE(s.sheet(true).words, (QList<PrintWords>{{"God's love",
                                                          "John 3:16–17 · KJV",
                                                          {{{}, "16 For God so loved the world, that he gave"},
                                                           {{}, "17 For God sent"}},
                                                          {},
                                                          {"KJV <notice> & \"more\""}}}));
    }

    void anAttributionThatIsOnlyTheAbbreviationPrintsOnce()
    {
        TestService s;
        s.notice.clear();
        s.addReading("John 3:16-17", "John 3:16-17");
        const PrintWords words = s.sheet(true).words.value(0);
        QCOMPARE(words.detail, "KJV");
        QCOMPARE(words.credits, QStringList());
    }

    // #208: section 12 of API.Bible's terms.
    void onePrintHasAtMost100VersesFromApiBible()
    {
        const auto reading = [](const QString &title, int chapter, int from, int to, bool api) {
            ScriptureExpansion e;
            e.song = Song{};
            e.fromApiBible = api;
            e.translations = {api ? "NXT" : "KJV"};
            e.attribution = e.translations.first();
            const auto at = [chapter](int v) { return VerseRange{"PSA", chapter, v, chapter, v}; };
            e.verses << ReadingVerse{"PSA.119.0", "", "A title.", 0, true, false, at(0)};
            for (int v = from; v <= to; ++v)
                e.verses << ReadingVerse{QStringLiteral("PSA.%1.%2").arg(chapter).arg(v), QString::number(v), "Words", 0, false, false, at(v)};
            e.verses << ReadingVerse{e.verses.last().id, e.verses.last().number, "continued.", 0, true, true, at(to)};
            return std::pair{title, e};
        };
        TestService s;
        for (const auto &[title, e] : {reading("First", 119, 1, 60, true), reading("Bundled", 118, 1, 150, false),
                                       reading("Second", 119, 61, 120, true), reading("Third", 120, 1, 5, true)}) {
            ServiceItem i = item(ServiceItem::Kind::Scripture, title);
            i.body = "Psalm 119";
            s.add(i, e.song, e);
        }
        const PrintSheet sheet = s.sheet(true);
        QCOMPARE(sheet.words.size(), 4);
        QCOMPARE(sheet.words[0].blocks.size(), 61);    // with its title
        QCOMPARE(sheet.words[0].blocks.last().text, "60 Words continued.");
        QCOMPARE(sheet.words[1].blocks.size(), 151);
        QCOMPARE(sheet.words[2].blocks.size(), 42);    // a title, 40 verses and the line
        QCOMPARE(sheet.words[2].blocks[40].text, "100 Words");
        const QString left = "Not printed from Psalm 119:101 on. One print can have at most 100 verses from API.Bible.";
        QCOMPARE(sheet.words[2].blocks.last().text, left);
        QCOMPARE(sheet.words[3].blocks.size(), 1);
        QCOMPARE(sheet.words[3].blocks.last().text, "Not printed from Psalm 120:1 on. One print can have at most 100 verses from API.Bible.");
        QVERIFY2(sheet.problems.contains("\"Second\": " + left), qPrintable(sheet.problems.join('\n')));
    }

    void aReadingInTwoTranslationsPrintsTheFirst_data()
    {
        QTest::addColumn<PassageLayout>("layout");
        QTest::newRow("side by side") << PassageLayout::SideBySide;
        QTest::newRow("alternating") << PassageLayout::Alternating;
    }
    void aReadingInTwoTranslationsPrintsTheFirst()
    {
        QFETCH(const PassageLayout, layout);
        TestService s;
        s.addReading("John 3:16-17", "John 3:16-17", {"KJV", "WEB"}, layout);
        const PrintWords words = s.sheet(true).words.value(0);
        QCOMPARE(words.detail, "KJV");
        QCOMPARE(words.blocks.value(1), (PrintBlock{{}, "17 For God sent"}));
        QCOMPARE(words.credits, QStringList{"KJV <notice> & \"more\""});
    }

    void textItemsPrintTheirTextAndPicturesDont()
    {
        TestService s;
        ServiceItem text = item(ServiceItem::Kind::Text, "Welcome");
        text.body = "Good morning\r\nand <b>welcome</b>";
        s.add(text);
        s.add(item(ServiceItem::Kind::Text, "Blank"));
        Song deck;
        deck.groups = {group({}, {QString()})};
        s.add(item(ServiceItem::Kind::Presentation, "Sermon"), deck);
        const PrintSheet sheet = s.sheet(true);
        QCOMPARE(sheet.rows.size(), 3);
        QCOMPARE(sheet.words, (QList<PrintWords>{{"Welcome", {}, {{{}, "Good morning\nand <b>welcome</b>"}}, {}, {}}}));
    }

    void aLibrarySongAppendsWhatItsDefaultOrderLeavesOut()
    {
        Song song = joy();
        song.credits.authors = "Isaac Watts";
        song.groups << group("Bridge", {"Repeat the sounding joy"}) << group("Interlude", {QString()})
                    << group("Tag", {"Hidden"});
        overrides::setSlideEnabled(song.groups[5].slideOverrides.emplaceBack(), false);
        const PrintSheet sheet = songPrintSheet(liveSong(song, {}, templateSet({}), {}), templateSet({}));
        QCOMPARE(sheet.title, "Joy");
        QVERIFY(sheet.rows.isEmpty());
        QCOMPARE(sheet.words.size(), 1);
        const PrintWords &words = sheet.words[0];
        QCOMPARE(words.title, QString());
        QCOMPARE(words.detail, "Order: Verse 1, Chorus, Verse 2, Chorus");
        QCOMPARE(words.blocks.size(), 3);
        QCOMPARE(words.notPlayed, (QList<PrintBlock>{{"Bridge", "Repeat the sounding joy"}}));
        QCOMPARE(words.credits, QStringList{"Joy — Isaac Watts"});
    }

    void aLibrarySongWithNoArrangementPrintsEveryGroup()
    {
        Song song = joy();
        song.arrangements.clear();
        const PrintSheet sheet = songPrintSheet(liveSong(song, {}, templateSet({}), {}), templateSet({}));
        QCOMPARE(sheet.words.value(0).detail, "Order: Verse 1, Chorus, Verse 2");
        QCOMPARE(sheet.words.value(0).blocks.size(), 3);
        QVERIFY(sheet.words.value(0).notPlayed.isEmpty());
    }

    // The sheet shows only the titles of these items, so the report tells the operator.
    void itemsWithoutTheirWordsAreNamed()
    {
        TestService s;
        s.addSong(joy());
        Song tooLong = joy();
        tooLong.title = "Long song";
        tooLong.groups[0].slides = QStringList(songlimits::kSlidesPerGroup + 1, "line");
        s.addSong(tooLong);
        s.add(item(ServiceItem::Kind::Song, "Gone"));
        Song blank;
        blank.title = "Blank";
        blank.groups = {group("Verse 1", {QString()})};
        s.addSong(blank);
        ServiceItem unlinked = item(ServiceItem::Kind::Placeholder, "From the plan");   // a plan's song, not linked yet
        unlinked.importSnapshot = {{"itemType", "song"}, {"song", QJsonObject{{"id", "7"}, {"title", "From the plan"}}}};
        s.add(unlinked);
        s.add(item(ServiceItem::Kind::Placeholder, "Deleted"));   // what a deleted song leaves in a service
        s.addReading("Not a chapter", "John 40");
        s.addReading("Whole chapter", "John 3");
        ServiceItem manuscript = item(ServiceItem::Kind::Text, "Manuscript");
        manuscript.body = QString(songlimits::kCharactersPerSlide + 1, 'a');
        s.add(manuscript);
        ServiceItem note = item(ServiceItem::Kind::Placeholder, "Offering");   // these have no words to miss
        note.importSnapshot = {{"itemType", "item"}, {"title", "Offering"}};
        s.add(note);
        s.add(item(ServiceItem::Kind::Presentation, "Deleted deck"));
        s.add(item(ServiceItem::Kind::Header, "End"));

        QCOMPARE(s.sheet().problems, QStringList());
        const PrintSheet sheet = s.sheet(true);
        const QStringList problems = sheet.problems;
        QCOMPARE(problems.size(), 8);
        QVERIFY2(problems[0].startsWith("\"Long song\": too many slides"), qPrintable(problems[0]));
        QCOMPARE(problems[1], "\"Gone\": it isn't in the library");
        QCOMPARE(problems[2], "\"Blank\": it has no lyrics to show");
        QCOMPARE(problems[3], "\"From the plan\": it isn't in the library");
        QCOMPARE(problems[4], "\"Deleted\": it isn't in the library");
        QCOMPARE(problems[5], "\"Not a chapter\": John 40 can't be shown: John has no such chapter");
        QCOMPARE(problems[6], "\"Whole chapter\": John 3 is 401 verses long, so only the first 400 show.");
        QVERIFY2(problems[7].startsWith("\"Manuscript\": too many characters"), qPrintable(problems[7]));
        QCOMPARE(sheet.words.size(), 2);
        QCOMPARE(sheet.words[1].blocks.size(), 400);
    }

    // The page names the fallback translation, so no words are missing.
    void aReadingInItsFallbackTranslationIsntAProblem()
    {
        TestService s;
        s.addReading("John 3:16-17", "John 3:16-17");
        s.items[0].expansion.warnings << "John 3:16-17 shows in KJV: no such translation: NLT";
        QCOMPARE(s.sheet(true).problems, QStringList());
    }

    void theSheetKnowsItsSongs()
    {
        TestService s;
        const Song song = joy();
        s.addSong(song);
        s.add(item(ServiceItem::Kind::Text, "Welcome"));
        QCOMPARE(s.sheet().songs, QList<QUuid>{song.id});
        QCOMPARE(songPrintSheet(liveSong(song, {}, templateSet({}), {}), templateSet({})).songs, QList<QUuid>{song.id});
    }

    void notesAndDescriptionsAreNowhereOnTheSheet()
    {
        TestService s;
        Song song = joy();
        song.groups[0].fitSlideOverrides();
        overrides::setSlideNotes(song.groups[0].slideOverrides[0], "SECRET note");
        s.addSong(song, [](ServiceItem &i) { i.importSnapshot = {{"description", "SECRET description"}, {"key", "G"}}; });
        ServiceItem note = item(ServiceItem::Kind::Placeholder, "Offering");
        note.importSnapshot = {{"description", "SECRET description"}};
        s.add(note);
        const PrintSheet sheet = s.sheet(true);
        QStringList all;
        for (const PrintRow &row : sheet.rows)
            all << row.title << row.detail << row.length;
        for (const PrintWords &words : sheet.words) {
            all << words.title << words.detail << words.credits;
            for (const PrintBlock &block : words.blocks)
                all << block.label << block.text;
        }
        QVERIFY(all.contains("Joy to the world\nLet earth receive"));
        QVERIFY2(all.filter("SECRET").isEmpty(), qPrintable(all.join('|')));
    }
};

QTEST_GUILESS_MAIN(PrintSheetTest)
#include "tst_printsheet.moc"

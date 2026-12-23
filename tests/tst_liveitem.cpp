#include "live/liveitem.h"
#include "media/mediafiles.h"
#include "presentation/presentationsong.h"
#include "scripture/itempassage.h"
#include "song/songjson.h"
#include "song/songlimits.h"
#include "template/overrides.h"
#include "template/template.h"

#include <QDir>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

Song sample()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy";
    s.groups = {Group{QUuid::createUuid(), "Verse 1", "#0078cc", {"Joy to the world", "Let earth receive"}},
                Group{QUuid::createUuid(), "Chorus", "#cc004f", {"And heaven and nature sing"}}};
    return s;
}

// A stored template whose main region is set apart by its font.
Template named(const QString &font)
{
    Template t = builtInLyricsTemplate();
    t.id = QUuid::createUuid();
    t.name = font;
    t.regions[0].style.fontFamily = font;
    return t;
}

ServiceItem songItem(const Song &song, const QJsonObject &overrides = {})
{
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Song;
    item.ref = song.id;
    item.title = song.title;
    item.overrides = overrides;
    return item;
}

QJsonObject pick(const Template &t) { return {{"template", t.id.toString(QUuid::WithoutBraces)}}; }

QJsonObject mainStyle(const QJsonObject &style) { return {{"regions", QJsonObject{{"main", style}}}}; }

// A service where every song uses `t`: item 0's second slide overrides the font, item 1
// overrides it for the whole item, item 2 doesn't.
QList<LiveItem> service(const Template &t, const QList<Song> &songs, const QList<ServiceItem> &items)
{
    QList<LiveItem> out;
    for (int i = 0; i < items.size(); ++i)
        out << liveItem(items[i], songs[i], templateSet({t}), {});
    return out;
}

// A scripture item and the song expansion made for it (#205): one group per slide, with its
// passage as StyledText and its reference and attribution in the other regions.
ServiceItem scriptureItem()
{
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Scripture;
    item.title = "John 3:16-17";
    item.body = "John 3:16-17";
    return item;
}

Song scriptureSong()
{
    Song s;
    s.title = "John 3:16-17";
    s.defaultTemplate = builtInScriptureTemplateId();
    s.groups = {Group{QUuid::createUuid(), "John 3:16", {}, {"16 For God so loved"}},
                Group{QUuid::createUuid(), "John 3:17", {}, {"17 For God sent"}}};
    s.groups[0].regionText = {{"main", "<font size=\"1\">16</font> For God so loved"},
                              {"reference", "John 3:16"}, {"attribution", "KJV"}};
    s.groups[1].regionText = {{"main", "<font size=\"1\">17</font> For God sent"},
                              {"reference", "John 3:17"}, {"attribution", "KJV"}};
    return s;
}

// A stored lyrics template that shows a credit region on `slides`.
Template credited(CreditSlides slides)
{
    Template t = named("Credited");
    t.creditSlides = slides;
    t.regions << creditRegion(t);
    return t;
}

// Returns sample() with credits, in template `t`.
Song creditedSong(const Template &t)
{
    Song s = sample();
    s.credits = {.ccliNumber = "1234567", .authors = "Isaac Watts"};
    s.defaultTemplate = t.id;
    return s;
}

QString fontOf(const LiveItem &live) { return live.slides.value(0).content->regions.value("main").style.fontFamily; }

} // namespace

class LiveItemTest : public QObject
{
    Q_OBJECT

private slots:
    void aLibrarySongRendersThroughTheBuiltInTemplate()
    {
        const LiveItem live = liveSong(sample(), {}, templateSet({}), {});
        QCOMPARE(live.slides.size(), 3);
        QCOMPARE(live.templateId(), builtInLyricsTemplateId());
        QVERIFY(!live.templateFellBack);
        const Template builtIn = builtInLyricsTemplate();
        for (const LiveSlide &s : live.slides) {
            QCOMPARE(s.content->regions.keys(), QList<QString>{"main"});
            QCOMPARE(s.content->regions["main"].text, s.slide.text);
            QCOMPARE(s.content->regions["main"].style, builtIn.regions[0].style);
            QCOMPARE(s.content->transition, builtIn.transitions.content);
        }
        QCOMPARE(live.slides[2].slide.text, QStringLiteral("And heaven and nature sing"));
    }

    void theTemplateIsTheItemsElseTheSongsElseTheBuiltIn()
    {
        const Template avenir = named("Avenir"), georgia = named("Georgia");
        const TemplateSet set = templateSet({avenir, georgia});
        Song song = sample();
        QCOMPARE(fontOf(liveItem(songItem(song), song, set, {})), builtInLyricsTemplate().regions[0].style.fontFamily);

        song.defaultTemplate = avenir.id;
        LiveItem live = liveItem(songItem(song), song, set, {});
        QCOMPARE(live.templateId(), avenir.id);
        QCOMPARE(fontOf(live), QStringLiteral("Avenir"));
        QCOMPARE(fontOf(liveSong(song, {}, set, {})), QStringLiteral("Avenir"));   // from the library too

        live = liveItem(songItem(song, pick(georgia)), song, set, {});
        QCOMPARE(live.templateId(), georgia.id);
        QCOMPARE(fontOf(live), QStringLiteral("Georgia"));
        QVERIFY(!live.templateFellBack);
    }

    // #531: a slide's own template takes precedence over the item's choice and the song's, for that
    // slide only.
    void aSlidesOwnTemplateWinsForThatSlide()
    {
        const Template avenir = named("Avenir"), georgia = named("Georgia"), futura = named("Futura");
        const TemplateSet set = templateSet({avenir, georgia, futura});
        Song song = sample();
        song.defaultTemplate = avenir.id;
        song.groups[0].fitSlideOverrides();
        song.groups[0].slideOverrides[1] = pick(futura);
        const auto fonts = [](const LiveItem &live) {
            QStringList out;
            for (const LiveSlide &s : live.slides)
                out << s.content->regions.value("main").style.fontFamily;
            return out;
        };

        LiveItem live = liveItem(songItem(song), song, set, {});
        QCOMPARE(fonts(live), (QStringList{"Avenir", "Futura", "Avenir"}));
        QCOMPARE(live.templateId(), avenir.id);
        QCOMPARE(live.templateOf(live.slides[0]).id, avenir.id);
        QCOMPARE(live.templateOf(live.slides[1]).id, futura.id);
        live = liveItem(songItem(song, pick(georgia)), song, set, {});
        QCOMPARE(fonts(live), (QStringList{"Georgia", "Futura", "Georgia"}));
        QCOMPARE(fonts(liveSong(song, {}, set, {})), (QStringList{"Avenir", "Futura", "Avenir"}));
        QVERIFY(!live.templateFellBack);
        QVERIFY(live.warnings.isEmpty());

        // The slide's override still applies on top of its own template.
        QJsonObject styled = pick(futura);
        QVERIFY(overrides::setProperty(styled, "main", "color", "#ffcc00").isEmpty());
        song.groups[0].slideOverrides[1] = styled;
        live = liveItem(songItem(song), song, set, {});
        QCOMPARE(live.slides[1].content->regions.value("main").style.fontFamily, QStringLiteral("Futura"));
        QCOMPARE(live.slides[1].content->regions.value("main").style.color, QStringLiteral("#ffcc00"));
    }

    // A slide's template that's gone or can't hold the text falls back to the item's template, not
    // the built-in. There's one warning however many slides pick it.
    void aSlidesMissingTemplateFallsBackToTheItems()
    {
        const Template avenir = named("Avenir");
        Template noMain = named("Georgia");
        noMain.regions[0].id = "lyrics";
        for (const QUuid &wanted : {QUuid::createUuid(), noMain.id}) {
            Song song = sample();
            song.defaultTemplate = avenir.id;
            song.groups[0].fitSlideOverrides();
            song.groups[0].slideOverrides = {{{"template", wanted.toString(QUuid::WithoutBraces)}},
                                             {{"template", wanted.toString(QUuid::WithoutBraces)}}};
            const LiveItem live = liveItem(songItem(song), song, templateSet({avenir, noMain}), {});
            QCOMPARE(live.slides.size(), 3);
            for (const LiveSlide &s : live.slides) {
                QCOMPARE(s.content->regions.value("main").style.fontFamily, QStringLiteral("Avenir"));
                QCOMPARE(live.templateOf(s).id, avenir.id);
            }
            QVERIFY(live.templateFellBack);
            QCOMPARE(live.warnings.size(), 1);
            QVERIFY2(live.warnings[0].contains("item's template"), qPrintable(live.warnings[0]));
        }
    }

    // A slide's own template supplies its transitions and its background. That background ranks
    // below the slide's, group's and song's backgrounds (#535).
    void aSlidesOwnTemplateBringsItsTransitionsAndBackground()
    {
        const Template avenir = named("Avenir");
        Template futura = named("Futura");
        futura.transitions.content = {TransitionKind::Fade, 300};
        futura.transitions.background = {TransitionKind::Fade, 900};
        futura.background = BackgroundRef::solid("#223344");
        Song song = sample();
        song.defaultTemplate = avenir.id;
        song.groups[0].fitSlideOverrides();
        song.groups[0].slideOverrides[1] = pick(futura);
        LiveItem live = liveItem(songItem(song), song, templateSet({avenir, futura}), {});
        QCOMPARE(live.slides[0].content->transition, avenir.transitions.content);
        QVERIFY(!live.slides[0].background);
        QCOMPARE(live.slides[1].content->transition, (Transition{TransitionKind::Fade, 300}));
        QCOMPARE(live.slides[1].background, (SlideBackground{futura.background, Transition{TransitionKind::Fade, 900},
                                                             SlideBackground::Source::Template}));

        song.groups[0].defaultBackground = BackgroundRef::solid("#556677");
        live = liveItem(songItem(song), song, templateSet({avenir, futura}), {});
        QCOMPARE(live.slides[1].background->background, BackgroundRef::solid("#556677"));
        QCOMPARE(live.slides[1].background->transition, (Transition{TransitionKind::Fade, 900}));
    }

    // Whether the credit goes on the first and last slides depends on the template each one renders
    // with.
    void theCreditGoesByEachSlidesTemplate()
    {
        const Template plain = named("Avenir"), first = credited(CreditSlides::First), last = credited(CreditSlides::Last);
        const QString credit = "Joy — Isaac Watts\nCCLI Song # 1234567";
        const auto credits = [&](const Song &song) {
            QList<bool> out;
            for (const LiveSlide &s : liveItem(songItem(song), song, templateSet({plain, first, last}), {}).slides)
                out << (s.content->regions.value("credit").text == credit);
            return out;
        };
        Song song = creditedSong(plain);
        song.groups[0].fitSlideOverrides();
        song.groups[1].fitSlideOverrides();
        song.groups[1].slideOverrides[0] = pick(last);
        QCOMPARE(credits(song), (QList<bool>{false, false, true}));
        song.groups[0].slideOverrides[0] = pick(first);
        QCOMPARE(credits(song), (QList<bool>{true, false, true}));
        // A template that puts it on the last slide doesn't put it on the first.
        song.groups[0].slideOverrides[0] = pick(last);
        QCOMPARE(credits(song), (QList<bool>{false, false, true}));
    }

    // Region text is checked against the template each slide renders with.
    void textForABoxIsWarnedByTheSlidesOwnTemplate()
    {
        Template boxed = named("Georgia");
        TextRegion label = newRegion(boxed, RegionSource::FixedText);
        label.id = "label";
        boxed.regions << label;
        const Template plain = named("Avenir");   // no "label" region
        Song song = sample();
        song.defaultTemplate = boxed.id;
        song.groups[0].fitSlideOverrides();
        overrides::setRegionText(song.groups[0].slideOverrides[0], "label", "Offering");
        overrides::setRegionText(song.groups[0].slideOverrides[1], "label", "Offering");
        LiveItem live = liveItem(songItem(song), song, templateSet({boxed, plain}), {});
        QVERIFY(live.warnings.isEmpty());

        overrides::setTemplate(song.groups[0].slideOverrides[1], plain.id);
        live = liveItem(songItem(song), song, templateSet({boxed, plain}), {});
        QCOMPARE(live.warnings, QStringList{
            QStringLiteral("Its template \"Avenir\" has no region \"label\", so 1 slide's text for it doesn't show.")});
    }

    void theBuiltInScriptureTemplateHasItsRegions()
    {
        const Template t = builtInScriptureTemplate();
        QCOMPARE(t.id, builtInScriptureTemplateId());
        QCOMPARE(t.kind, TemplateKind::Scripture);
        QVERIFY(t.region("main") && t.region("reference") && t.region("attribution"));
        QVERIFY(isBuiltInTemplate(t.id));
        QVERIFY(templateSet({}).contains(t.id));
        QCOMPARE(builtInTemplateFor(TemplateKind::Scripture).id, t.id);
        // The passage sits above the reference and attribution.
        QVERIFY(t.region("main")->style.frame.bottom() <= t.region("reference")->style.frame.top());
        QVERIFY(t.region("main")->style.frame.bottom() <= t.region("attribution")->style.frame.top());
    }

    // #205: a scripture item renders the song its expansion made, as a song item does, through
    // the song's template: the built-in scripture one. Every region gets its text.
    void aScriptureItemRendersItsSongInEveryRegion()
    {
        const LiveItem live = liveItem(scriptureItem(), scriptureSong(), templateSet({}), {});
        QCOMPARE(live.templateId(), builtInScriptureTemplateId());
        QVERIFY(live.warnings.isEmpty());
        QCOMPARE(live.slides.size(), 2);
        const Content &c = *live.slides[1].content;
        QCOMPARE(c.regions["main"].text, QStringLiteral("<font size=\"1\">17</font> For God sent"));
        QVERIFY(c.regions["main"].styled);
        QCOMPARE(c.regions["reference"].text, QStringLiteral("John 3:17"));
        QCOMPARE(c.regions["attribution"].text, QStringLiteral("KJV"));
        QCOMPARE(c.regions["attribution"].style, builtInScriptureTemplate().region("attribution")->style);
        QCOMPARE(live.slides[1].slide.text, QStringLiteral("17 For God sent"));   // the stage's, plain
        QCOMPARE(live.slides[1].slide.groupLabel, QStringLiteral("John 3:17"));

        QVERIFY(liveItem(scriptureItem(), std::nullopt, templateSet({}), {}).slides.isEmpty());
    }

    // A reading whose template is gone falls back to the built-in scripture template, not
    // Lyrics, so its reference and attribution keep their regions.
    void aScriptureItemWithAMissingTemplateFallsBackToScripture()
    {
        Song song = scriptureSong();
        song.defaultTemplate = QUuid::createUuid();
        const LiveItem live = liveItem(scriptureItem(), song, templateSet({}), {});
        QVERIFY(live.templateFellBack);
        QCOMPARE(live.templateId(), builtInScriptureTemplateId());
        QCOMPARE(live.slides[0].content->regions["attribution"].text, QStringLiteral("KJV"));
        QCOMPARE(chooseTemplate(templateSet({}), {}, TemplateKind::Scripture).tmpl.id, builtInScriptureTemplateId());

        // One with no main region says so in words that fit a reading.
        Template empty = builtInScriptureTemplate();
        empty.id = QUuid::createUuid();
        empty.name = "Empty";
        empty.regions.removeFirst();
        const TemplateChoice choice = chooseTemplate(templateSet({empty}), empty.id, TemplateKind::Scripture);
        QCOMPARE(choice.tmpl.id, builtInScriptureTemplateId());
        QVERIFY2(!choice.problem.contains("lyrics") && choice.problem.contains("main text region"),
                 qPrintable(choice.problem));
    }

    // #417: a reading can take its reference look from a second scripture template. Only the
    // reference changes. The passage and its attribution keep the verse template's look.
    void aReadingsReferenceTemplateDrawsItsReference()
    {
        Template look = builtInScriptureTemplate();
        look.id = QUuid::createUuid();
        look.name = "Lower left";
        look.regions[0].style.fontFamily = "Georgia";   // its main region doesn't count
        TextRegion &lookRef = *std::find_if(look.regions.begin(), look.regions.end(),
                                            [](const TextRegion &r) { return r.id == "reference"; });
        lookRef.style.frame = QRectF(0.05, 0.85, 0.4, 0.1);
        lookRef.style.fontFamily = "Menlo";
        const RegionStyle lookRefStyle = lookRef.style;

        ServiceItem reading = scriptureItem();
        itempassage::setReferenceTemplate(reading.passage, look.id);
        const Template verse = builtInScriptureTemplate();
        const LiveItem live = liveItem(reading, scriptureSong(), templateSet({look}), {});
        QVERIFY2(live.warnings.isEmpty(), qPrintable(live.warnings.join('\n')));
        QVERIFY(!live.templateFellBack);
        QCOMPARE(live.templateId(), verse.id);
        const Content &c = *live.slides[1].content;
        QCOMPARE(c.regions["reference"].text, QStringLiteral("John 3:17"));
        QCOMPARE(c.regions["reference"].style, lookRefStyle);
        QCOMPARE(c.regions["reference"].order, int(verse.regions.size()) - 1);   // the top region
        QCOMPARE(c.regions["main"].style, verse.region("main")->style);
        QCOMPARE(c.regions["attribution"].style, verse.region("attribution")->style);

        // The item's own override of the reference still applies over the chosen look.
        reading.overrides = QJsonObject{{"regions", QJsonObject{{"reference", QJsonObject{{"color", "#ff0000"}}}}}};
        const LiveItem overridden = liveItem(reading, scriptureSong(), templateSet({look}), {});
        QCOMPARE(overridden.slides[0].content->regions["reference"].style.color, QStringLiteral("#ff0000"));
        QCOMPARE(overridden.slides[0].content->regions["reference"].style.frame, lookRefStyle.frame);

        // A slide with its own template (#531) still takes the reference from the chosen look.
        Template own = builtInScriptureTemplate();
        own.id = QUuid::createUuid();
        own.regions[0].style.fontFamily = "Futura";
        Song song = scriptureSong();
        song.groups[0].slideOverrides = {pick(own)};
        reading.overrides = {};
        const LiveItem perSlide = liveItem(reading, song, templateSet({look, own}), {});
        QCOMPARE(perSlide.slides[0].content->regions["main"].style.fontFamily, QStringLiteral("Futura"));
        QCOMPARE(perSlide.slides[0].content->regions["reference"].style, lookRefStyle);
        QCOMPARE(perSlide.slides[1].content->regions["main"].style, verse.region("main")->style);
    }

    // A verse template with no reference region still shows the reference in the chosen look.
    void aReferenceTemplateShowsTheReferenceAVerseTemplateLacks()
    {
        Template plain = builtInScriptureTemplate();
        plain.id = QUuid::createUuid();
        plain.regions.removeIf([](const TextRegion &r) { return r.id == "reference"; });
        Template look = builtInScriptureTemplate();
        look.id = QUuid::createUuid();

        ServiceItem reading = scriptureItem();
        reading.overrides = pick(plain);
        itempassage::setReferenceTemplate(reading.passage, look.id);
        const LiveItem live = liveItem(reading, scriptureSong(), templateSet({plain, look}), {});
        QCOMPARE(live.templateId(), plain.id);
        QCOMPARE(live.slides[0].content->regions["reference"].text, QStringLiteral("John 3:16"));
        QCOMPARE(live.slides[0].content->regions["reference"].style, look.region("reference")->style);
    }

    // If the reference template is gone or has no reference region, the verse template's
    // reference shows and a warning tells the operator. Preflight counts it as a missing template.
    void aMissingReferenceTemplateFallsBackToTheVerseTemplates()
    {
        const Template verse = builtInScriptureTemplate();
        ServiceItem reading = scriptureItem();
        itempassage::setReferenceTemplate(reading.passage, QUuid::createUuid());
        const LiveItem gone = liveItem(reading, scriptureSong(), templateSet({}), {});
        QVERIFY(gone.templateFellBack);
        QCOMPARE(gone.warnings.size(), 1);
        QVERIFY2(gone.warnings[0].contains("reference template isn't in the library"), qPrintable(gone.warnings[0]));
        QCOMPARE(gone.slides[0].content->regions["reference"].style, verse.region("reference")->style);
        QCOMPARE(gone.slides[0].content->regions["reference"].text, QStringLiteral("John 3:16"));

        Template noReference = builtInScriptureTemplate();
        noReference.id = QUuid::createUuid();
        noReference.name = "Verses only";
        noReference.regions.removeIf([](const TextRegion &r) { return r.id == "reference"; });
        itempassage::setReferenceTemplate(reading.passage, noReference.id);
        const LiveItem lacking = liveItem(reading, scriptureSong(), templateSet({noReference}), {});
        QVERIFY(lacking.templateFellBack);
        QCOMPARE(lacking.warnings.size(), 1);
        QVERIFY2(lacking.warnings[0].contains("\"Verses only\" has no reference region"), qPrintable(lacking.warnings[0]));
        QCOMPARE(lacking.slides[0].content->regions["reference"].style, verse.region("reference")->style);
    }

    // A reference template set by hand without a reference region changes nothing, rather
    // than drawing from a region that isn't there.
    void aReferenceTemplateWithoutTheRegionDrawsTheVerseTemplate()
    {
        LiveItem live;
        live.tmpl = builtInScriptureTemplate();
        Template versesOnly = builtInScriptureTemplate();
        versesOnly.regions.removeIf([](const TextRegion &r) { return r.id == "reference"; });
        live.referenceTmpl = versesOnly;
        QCOMPARE(live.drawnTemplate(), live.tmpl);
    }

    // Only a reading has a reference template. One stored on another kind's passage is ignored.
    void onlyAReadingTakesAReferenceTemplate()
    {
        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.title = "Welcome";
        text.body = "Welcome";
        itempassage::setReferenceTemplate(text.passage, QUuid::createUuid());
        const LiveItem live = liveItem(text, std::nullopt, templateSet({}), {});
        QVERIFY(live.warnings.isEmpty());
        QVERIFY(!live.templateFellBack);
    }

    // A text box added to a lyrics or scripture template shows its fixed text, plain, on every
    // slide (#397). The slide's own text stays in "main".
    void anAddedTextBoxShowsItsFixedTextOnEverySlide()
    {
        Template lyrics = named("Georgia");
        TextRegion label = newRegion(lyrics, RegionSource::FixedText);
        label.text = QStringLiteral("Sing <along>");
        lyrics.regions << label;
        const LiveItem live = liveItem(songItem(sample(), pick(lyrics)), sample(), templateSet({lyrics}), {});
        QCOMPARE(live.slides.size(), 3);
        for (const LiveSlide &s : live.slides) {
            QCOMPARE(s.content->regions["text"].text, QStringLiteral("Sing <along>"));
            QVERIFY(!s.content->regions["text"].styled);
        }
        QCOMPARE(live.slides[1].content->regions["main"].text, QStringLiteral("Let earth receive"));
        QVERIFY(live.warnings.isEmpty());

        Template scripture = builtInScriptureTemplate();
        scripture.id = QUuid::createUuid();
        scripture.regions << label;
        ServiceItem reading = scriptureItem();
        reading.overrides = pick(scripture);
        const LiveItem read = liveItem(reading, scriptureSong(), templateSet({scripture}), {});
        QCOMPARE(read.slides[1].content->regions["text"].text, QStringLiteral("Sing <along>"));
        QCOMPARE(read.slides[1].content->regions["reference"].text, QStringLiteral("John 3:17"));
    }

    // #504: a slide's own text for an added box shows in place of the template's text, on that
    // slide alone. "" blanks the box there. Only fixed-text boxes read it, so "main" keeps the lyric.
    void aSlidesOwnTextShowsInAnAddedBox()
    {
        Template lyrics = named("Georgia");
        TextRegion label = newRegion(lyrics, RegionSource::FixedText);
        label.text = QStringLiteral("Sing along");
        lyrics.regions << label;
        Song song = sample();
        Group &verse = song.groups[0];
        verse.fitSlideOverrides();
        overrides::setRegionText(verse.slideOverrides[0], "text", "Communion");
        overrides::setRegionText(verse.slideOverrides[1], "text", "");
        overrides::setRegionText(verse.slideOverrides[1], "main", "Not a lyric");
        const LiveItem live = liveItem(songItem(song, pick(lyrics)), song, templateSet({lyrics}), {});
        QCOMPARE(live.slides[0].content->regions["text"].text, QStringLiteral("Communion"));
        QVERIFY(!live.slides[0].content->regions["text"].styled);
        QCOMPARE(live.slides[1].content->regions["text"].text, QString());
        QCOMPARE(live.slides[1].content->regions["main"].text, QStringLiteral("Let earth receive"));
        QCOMPARE(live.slides[2].content->regions["text"].text, QStringLiteral("Sing along"));
        QVERIFY(live.warnings.isEmpty());
    }

    // #504: when a template loses a box, the slides' text for it stays stored, and the item reports
    // how many of the song's slides have text that doesn't show, whatever the arrangement plays.
    void textForABoxTheTemplateLostIsKeptAndWarned()
    {
        const Template lyrics = named("Georgia");   // no "label" region
        Song song = sample();
        for (Group &g : song.groups) {
            g.fitSlideOverrides();
            overrides::setRegionText(g.slideOverrides[0], "label", "Offering");
        }
        song.arrangements = {Arrangement{QUuid::createUuid(), "Twice", {song.groups[0].id, song.groups[0].id}, {}}};
        ServiceItem item = songItem(song, pick(lyrics));
        item.arrangement = song.arrangements[0].id;
        const LiveItem live = liveItem(item, song, templateSet({lyrics}), {});
        QCOMPARE(live.warnings, QStringList{
            QStringLiteral("Its template \"Georgia\" has no region \"label\", so 2 slides' text for it doesn't show.")});
        QCOMPARE(overrides::regionText(live.song.groups[0].slideOverrides[0], "label"), QStringLiteral("Offering"));
    }

    // Each region carries its place in the template's list. The outputs draw regions in that
    // order, later ones on top (#397).
    void eachRegionCarriesItsDrawingOrder()
    {
        Template lyrics = named("Georgia");
        lyrics.regions.prepend(newRegion(lyrics, RegionSource::FixedText));   // under the lyrics
        const LiveItem live = liveItem(songItem(sample(), pick(lyrics)), sample(), templateSet({lyrics}), {});
        QCOMPARE(live.slides[0].content->regions["text"].order, 0);
        QCOMPARE(live.slides[0].content->regions["main"].order, 1);
    }

    // A lyric's text is plain.
    void aSongsTextIsPlain()
    {
        const LiveItem live = liveItem(songItem(sample()), sample(), templateSet({}), {});
        QVERIFY(!live.slides[0].content->regions["main"].styled);
    }

    // #205: attribution can't silently disappear. A template with no attribution region puts
    // it at the end of the passage, and the item says so.
    void withNoAttributionRegionTheAttributionEndsThePassage()
    {
        const Template georgia = named("Georgia");   // a lyrics template: "main" only
        ServiceItem item = scriptureItem();
        item.overrides = pick(georgia);
        const LiveItem live = liveItem(item, scriptureSong(), templateSet({georgia}), {});
        QCOMPARE(live.templateId(), georgia.id);
        const ContentRegion main = live.slides[0].content->regions["main"];
        QCOMPARE(main.text, QStringLiteral("<font size=\"1\">16</font> For God so loved<br>KJV"));
        QVERIFY(main.styled);
        QCOMPARE(live.warnings.size(), 1);
        QVERIFY2(live.warnings[0].contains("attribution"), qPrintable(live.warnings[0]));

        // Plain text is escaped before the attribution joins it.
        Song song = scriptureSong();
        song.groups[0].regionText.remove("main");
        song.groups[0].slides = {"1 < 2"};
        const LiveItem plain = liveItem(item, song, templateSet({georgia}), {});
        QCOMPARE(plain.slides[0].content->regions["main"].text, QStringLiteral("1 &lt; 2<br>KJV"));
    }

    // #363: a text item draws with the built-in Title template, which keeps the look it had
    // before title templates existed. If the item picks a title template, it draws with that one.
    void aTextItemUsesItsOverrideElseTheBuiltInTitle()
    {
        Template georgia = named("Georgia");
        georgia.kind = TemplateKind::Title;
        const TemplateSet set = templateSet({georgia});
        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.title = "Welcome";
        text.body = "Welcome!";
        LiveItem live = liveItem(text, std::nullopt, set, {});
        QCOMPARE(live.templateId(), builtInTitleTemplateId());
        QVERIFY(live.warnings.isEmpty());
        QCOMPARE(live.slides[0].content->regions["main"].text, QStringLiteral("Welcome!"));
        QCOMPARE(live.slides[0].content->regions["main"].style, builtInLyricsTemplate().regions[0].style);
        text.overrides = pick(georgia);
        live = liveItem(text, std::nullopt, set, {});
        QCOMPARE(live.templateId(), georgia.id);
        QCOMPARE(fontOf(live), QStringLiteral("Georgia"));

        // After its template is deleted, the item uses the built-in Title and reports the fallback.
        live = liveItem(text, std::nullopt, templateSet({}), {});
        QCOMPARE(live.templateId(), builtInTitleTemplateId());
        QVERIFY(live.templateFellBack);
        QCOMPARE(live.warnings.size(), 1);
        QVERIFY2(live.warnings[0].contains("\"Title\""), qPrintable(live.warnings[0]));
    }

    // #363: each item kind draws with its own kind of template, which its Template menu lists.
    void eachItemKindHasItsKindOfTemplate()
    {
        QCOMPARE(templateKindFor(ServiceItem::Kind::Song), TemplateKind::Lyrics);
        QCOMPARE(templateKindFor(ServiceItem::Kind::Scripture), TemplateKind::Scripture);
        QCOMPARE(templateKindFor(ServiceItem::Kind::Text), TemplateKind::Title);
        QCOMPARE(templateKindFor(ServiceItem::Kind::Presentation), TemplateKind::Lyrics);
        QCOMPARE(templateKindFor(ServiceItem::Kind::Media), TemplateKind::Lyrics);
    }

    // Decided in #363, still open in #498. A header stays a divider in the service and shows
    // nothing on screen, so Next and Previous skip it.
    void aHeaderHasNoSlides()
    {
        ServiceItem header;
        header.id = QUuid::createUuid();
        header.kind = ServiceItem::Kind::Header;
        header.title = "Worship";
        QVERIFY(liveItem(header, std::nullopt, templateSet({}), {}).slides.isEmpty());
    }

    // PR #123 review: a song stored before the override limits still goes live; the oversized
    // style is left out, and the operator told.
    void anOversizedSlideOverrideIsLeftOutNotFatal()
    {
        Song song = sample();
        song.groups[0].slideOverrides = {mainStyle({{"color", "#ff0000"}, {"later", QString(20 * 1024, 'x')}}), {}};
        const LiveItem live = liveSong(song, {}, templateSet({}), {});
        QVERIFY2(live.error.isEmpty(), qPrintable(live.error));
        QCOMPARE(live.slides.size(), 3);
        QCOMPARE(live.slides[0].content->regions["main"].style.color, builtInLyricsTemplate().regions[0].style.color);
        QCOMPARE(live.warnings.size(), 1);
        QVERIFY2(live.warnings[0].contains("too much style"), qPrintable(live.warnings[0]));
    }

    // Phase 3 acceptance (#93): a template change shows on every slide that doesn't override it.
    void changingTheTemplatesFontChangesEverySlideButOverriddenOnes()
    {
        Template t = named("Avenir");
        QList<Song> songs{sample(), sample(), sample()};
        for (Song &s : songs)
            s.defaultTemplate = t.id;
        songs[0].groups[0].slideOverrides = {{}, mainStyle({{"fontFamily", "Courier"}})};
        const QList<ServiceItem> items{songItem(songs[0]), songItem(songs[1], mainStyle({{"fontFamily", "Menlo"}})),
                                       songItem(songs[2])};
        auto fonts = [](const QList<LiveItem> &service) {
            QStringList out;
            for (const LiveItem &item : service)
                for (const LiveSlide &s : item.slides)
                    out << s.content->regions["main"].style.fontFamily;
            return out;
        };
        QCOMPARE(fonts(service(t, songs, items)),
                 (QStringList{"Avenir", "Courier", "Avenir", "Menlo", "Menlo", "Menlo", "Avenir", "Avenir", "Avenir"}));

        t.regions[0].style.fontFamily = "Georgia";
        t.regions[0].style.color = "#ffcc00";
        const QList<LiveItem> after = service(t, songs, items);
        QCOMPARE(fonts(after),
                 (QStringList{"Georgia", "Courier", "Georgia", "Menlo", "Menlo", "Menlo", "Georgia", "Georgia", "Georgia"}));
        for (const LiveItem &item : after)   // what nothing overrides follows the template everywhere
            for (const LiveSlide &s : item.slides)
                QCOMPARE(s.content->regions["main"].style.color, QStringLiteral("#ffcc00"));
    }

    // Phase 3 acceptance (#93): moving the lyrics region moves it on every slide.
    void movingTheLyricsRegionMovesItOnEverySlide()
    {
        Template t = named("Avenir");
        Song song = sample();
        song.defaultTemplate = t.id;
        song.groups[1].slideOverrides = {mainStyle({{"color", "#ff0000"}})};   // overrides something else
        const ServiceItem item = songItem(song, mainStyle({{"weight", 800}}));
        const QRectF lowerThird(0.05, 0.7, 0.9, 0.25);
        t.regions[0].style.frame = lowerThird;
        const LiveItem live = liveItem(item, song, templateSet({t}), {});
        QCOMPARE(live.slides.size(), 3);
        for (const LiveSlide &s : live.slides)
            QCOMPARE(s.content->regions["main"].style.frame, lowerThird);
        QCOMPARE(liveSong(song, {}, templateSet({t}), {}).slides[1].content->regions["main"].style.frame, lowerThird);
    }

    void aMissingTemplateFallsBackToTheBuiltInWithOneWarning()
    {
        Song song = sample();
        song.defaultTemplate = QUuid::createUuid();   // deleted, or never loaded
        const LiveItem live = liveItem(songItem(song), song, templateSet({}), {});
        QCOMPARE(live.slides.size(), 3);   // never a blank output
        QCOMPARE(live.templateId(), builtInLyricsTemplateId());
        QVERIFY(live.templateFellBack);
        QCOMPARE(fontOf(live), builtInLyricsTemplate().regions[0].style.fontFamily);
        QCOMPARE(live.warnings.size(), 1);   // one for the item, not one per slide
        QVERIFY(live.warnings[0].contains("built-in"));

        const LiveItem fine = liveItem(songItem(sample()), sample(), templateSet({}), {});
        QVERIFY(!fine.templateFellBack);
        QVERIFY(fine.warnings.isEmpty());
    }

    // #93 review: the text goes in "main", so a template without it can't hold the lyrics and
    // falls back like a missing one.
    void aTemplateWithNoMainRegionFallsBackToTheBuiltIn()
    {
        Template renamed = named("Georgia");
        renamed.regions[0].id = "lyrics";
        Template empty = named("Avenir");
        empty.regions.clear();
        for (const Template &t : {renamed, empty}) {
            Song song = sample();
            song.defaultTemplate = t.id;
            const LiveItem live = liveItem(songItem(song), song, templateSet({t}), {});
            QCOMPARE(live.templateId(), builtInLyricsTemplateId());
            QVERIFY(live.templateFellBack);
            QCOMPARE(live.slides[0].content->regions.value("main").text, song.groups[0].slides[0]);
            QCOMPARE(live.warnings.size(), 1);
            QVERIFY(live.warnings[0].contains("built-in"));
        }
    }

    void badOverrideValuesAreReportedOncePerItem()
    {
        Song song = sample();
        song.groups[0].slideOverrides = {mainStyle({{"weight", 2.5}}), mainStyle({{"weight", 2.5}})};
        const LiveItem live = liveItem(songItem(song, mainStyle({{"color", "gold"}})), song, templateSet({}), {});
        QCOMPARE(live.warnings.size(), 2);   // the item's bad color on all 3 slides, the slides' weight on 2
        QCOMPARE(live.slides[0].content->regions["main"].style.color, builtInLyricsTemplate().regions[0].style.color);
    }

    // #96: the item's transition, then the slide's; cuts unless something says otherwise.
    void theTransitionIsTheTemplatesThenTheItemsThenTheSlides()
    {
        const Song plain = sample();
        const LiveItem builtIn = liveItem(songItem(plain), plain, templateSet({}), {});
        for (const LiveSlide &s : builtIn.slides)
            QCOMPARE(s.content->transition.kind, TransitionKind::Cut);

        Song song = sample();
        song.groups[1].slideOverrides = {{{"transition", QJsonObject{{"kind", "cut"}}}}};
        const QJsonObject itemFade{{"transition", QJsonObject{{"kind", "fade"}, {"ms", 250}}}};
        const LiveItem live = liveItem(songItem(song, itemFade), song, templateSet({}), {});
        QCOMPARE(live.slides[0].content->transition, (Transition{TransitionKind::Fade, 250}));
        QCOMPARE(live.slides[1].content->transition, (Transition{TransitionKind::Fade, 250}));
        QCOMPARE(live.slides[2].content->transition, (Transition{TransitionKind::Cut, 250}));
        QVERIFY(live.warnings.isEmpty());
    }

    // #99: each slide's background is the item's override, else its group's default, else the
    // song's, else none, with the template's background transition.
    void aSlidesBackgroundIsTheItemsThenTheGroupsThenTheSongs()
    {
        Template t = named("Avenir");
        t.transitions.background = {TransitionKind::Fade, 700};
        const QUuid songBg = QUuid::createUuid(), groupBg = QUuid::createUuid(), itemBg = QUuid::createUuid();
        Song song = sample();
        song.defaultTemplate = t.id;
        song.defaultBackground = BackgroundRef::media(songBg);
        song.groups[1].defaultBackground = BackgroundRef::media(groupBg);
        auto backgrounds = [](const LiveItem &live) {
            QList<QUuid> out;
            for (const LiveSlide &s : live.slides)
                out << (s.background ? s.background->background.mediaAsset() : QUuid());
            return out;
        };

        const LiveItem live = liveItem(songItem(song), song, templateSet({t}), {});
        QCOMPARE(backgrounds(live), (QList<QUuid>{songBg, songBg, groupBg}));
        for (const LiveSlide &s : live.slides)
            QCOMPARE(s.background->transition, (Transition{TransitionKind::Fade, 700}));
        QCOMPARE(backgrounds(liveSong(song, {}, templateSet({t}), {})), (QList<QUuid>{songBg, songBg, groupBg}));

        QJsonObject overrides;
        overrides::setBackground(overrides, BackgroundRef::media(itemBg));
        QCOMPARE(backgrounds(liveItem(songItem(song, overrides), song, templateSet({t}), {})), (QList<QUuid>{itemBg, itemBg, itemBg}));

        // A blank step the song has no group for (Planning Center's Intro) takes the song's.
        ServiceItem custom = songItem(song);
        custom.customSequence = {"Intro", "Chorus"};
        QCOMPARE(backgrounds(liveItem(custom, song, templateSet({t}), {})), (QList<QUuid>{songBg, groupBg}));

        // With none set anywhere the slides carry no background, so the live one stays.
        const Song plain = sample();
        QCOMPARE(backgrounds(liveItem(songItem(plain), plain, templateSet({}), {})), (QList<QUuid>{{}, {}, {}}));
    }

    void aTextItemCarriesOnlyItsOwnBackground()
    {
        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.body = "Welcome!";
        QVERIFY(!liveItem(text, std::nullopt, templateSet({}), {}).slides[0].background);
        const QUuid asset = QUuid::createUuid();
        overrides::setBackground(text.overrides, BackgroundRef::media(asset));
        QCOMPARE(liveItem(text, std::nullopt, templateSet({}), {}).slides[0].background->background.mediaAsset(), asset);
    }

    // A media item is one slide carrying its asset as the background and no text, so the
    // lyrics on screen stay (#99).
    void aMediaItemIsOneSlideWithABackgroundAndNoText()
    {
        ServiceItem media;
        media.id = QUuid::createUuid();
        media.kind = ServiceItem::Kind::Media;
        media.title = "Countdown";
        media.ref = QUuid::createUuid();
        const LiveItem live = liveItem(media, std::nullopt, templateSet({}), {});
        QVERIFY(live.error.isEmpty());
        QCOMPARE(live.slides.size(), 1);
        QVERIFY(!live.slides[0].content);
        QCOMPARE(live.slides[0].background, (SlideBackground{BackgroundRef::media(media.ref), builtInLyricsTemplate().transitions.background,
                                                             SlideBackground::Source::Item}));
        QCOMPARE(live.slides[0].slide.groupLabel, QStringLiteral("Countdown"));
        QCOMPARE(live.song.title, QStringLiteral("Countdown"));   // the journal keeps it
        QCOMPARE(liveItem(media, live.song, templateSet({}), {}), live);   // recovery renders it the same

        // Its template's background transition, when the item picks one.
        Template t = named("Avenir");
        t.transitions.background = {TransitionKind::Fade, 900};
        media.overrides = pick(t);
        QCOMPARE(liveItem(media, std::nullopt, templateSet({t}), {}).slides[0].background->transition,
                 (Transition{TransitionKind::Fade, 900}));

        // A Planning Center media item with no file in the library yet has nothing to show.
        media.ref = QUuid();
        QVERIFY(liveItem(media, std::nullopt, templateSet({}), {}).slides.isEmpty());
    }

    // Recovery re-renders from the journal, which keeps the live item's own song.
    void anItemKeepsItsSourceAndRendersTheSameFromItsOwnSong()
    {
        const Song song = sample();
        ServiceItem item = songItem(song, mainStyle({{"weight", 800}}));
        item.customSequence = {"Intro", "Verse 1", "Chorus", "Ending"};   // adds blank groups and an arrangement
        const LiveItem live = liveItem(item, song, templateSet({}), {});
        QCOMPARE(live.source, std::optional(item));
        QCOMPARE(live.slides.size(), 5);
        QCOMPARE(liveItem(item, live.song, templateSet({}), {}), live);
    }

    // #362: the credit names the song, its authors and copyright as stored, and its CCLI song
    // number with the church's license. Each part appears only when it's there.
    void theCreditLineShowsWhatTheSongHas_data()
    {
        QTest::addColumn<Credits>("credits");
        QTest::addColumn<QString>("license");
        QTest::addColumn<QString>("expected");
        const Credits full{.ccliNumber = "1234567", .authors = "Isaac Watts, Lowell Mason", .copyright = "Public Domain"};
        QTest::newRow("everything") << full << "7654321"
                                    << "Joy — Isaac Watts, Lowell Mason\nPublic Domain\nCCLI Song # 1234567 · CCLI License # 7654321";
        QTest::newRow("no license set") << full << ""
                                        << "Joy — Isaac Watts, Lowell Mason\nPublic Domain\nCCLI Song # 1234567";
        QTest::newRow("no song number: the license isn't for it")
            << Credits{.authors = "Isaac Watts"} << "7654321" << "Joy — Isaac Watts";
        QTest::newRow("only a copyright") << Credits{.copyright = "© 2020 Sample Music"} << "" << "Joy\n© 2020 Sample Music";
        QTest::newRow("only a song number") << Credits{.ccliNumber = "1234567"} << "7654321"
                                            << "Joy\nCCLI Song # 1234567 · CCLI License # 7654321";
        // A title alone isn't a credit. This covers a church that doesn't use CCLI and a
        // text item.
        QTest::newRow("none") << Credits{} << "7654321" << "";
        QTest::newRow("only blanks") << Credits{.ccliNumber = " ", .authors = "\t", .copyright = "\n"} << "7654321" << "";
        // Imported copyrights can span several lines. Each part still starts on its own line.
        QTest::newRow("spaces and line breaks") << Credits{.authors = "  Isaac\nWatts ", .copyright = "© 2020\r\nSample  Music"}
                                                << "  7654321 " << "Joy — Isaac Watts\n© 2020 Sample Music";
        QTest::newRow("artist and album aren't credits") << Credits{.artist = "Band", .album = "Live"} << "" << "";
    }

    void theCreditLineShowsWhatTheSongHas()
    {
        QFETCH(Credits, credits);
        QFETCH(QString, license);
        QFETCH(QString, expected);
        QCOMPARE(creditLine(QStringLiteral("Joy"), credits, license), expected);
    }

    // #362: the template sets which of a song's slides carry the credit. The other slides
    // leave the credit region empty.
    void theCreditShowsOnTheSlidesTheTemplateSets_data()
    {
        QTest::addColumn<CreditSlides>("slides");
        QTest::addColumn<QList<bool>>("shown");   // per slide of sample(): three slides
        QTest::newRow("none") << CreditSlides::None << QList<bool>{false, false, false};
        QTest::newRow("first") << CreditSlides::First << QList<bool>{true, false, false};
        QTest::newRow("last") << CreditSlides::Last << QList<bool>{false, false, true};
        QTest::newRow("first and last") << CreditSlides::FirstAndLast << QList<bool>{true, false, true};
    }

    void theCreditShowsOnTheSlidesTheTemplateSets()
    {
        QFETCH(CreditSlides, slides);
        QFETCH(QList<bool>, shown);
        const Template t = credited(slides);
        const QString credit = "Joy — Isaac Watts\nCCLI Song # 1234567 · CCLI License # 7654321";
        for (const LiveItem &live : {liveItem(songItem(creditedSong(t)), creditedSong(t), templateSet({t}), "7654321"),
                                     liveSong(creditedSong(t), {}, templateSet({t}), "7654321")}) {
            QCOMPARE(live.slides.size(), shown.size());
            for (qsizetype i = 0; i < shown.size(); ++i) {
                const ContentRegion r = live.slides[i].content->regions.value("credit");
                QCOMPARE(r.text, shown[i] ? credit : QString());
                QVERIFY(!r.styled);   // plain text: a "<" in a copyright is drawn, not read as markup
                QCOMPARE(r.style, t.region("credit")->style);
            }
            QCOMPARE(live.ccliLicense, QStringLiteral("7654321"));
        }
    }

    // Skipped slides don't count. The credit goes on the first and last slides that show,
    // both live and in the editor's preview, which also shows the skipped slides.
    void theCreditSkipsDisabledSlides()
    {
        const Template t = credited(CreditSlides::FirstAndLast);
        Song song = creditedSong(t);
        song.groups[0].fitSlideOverrides();
        song.groups[1].fitSlideOverrides();
        overrides::setSlideEnabled(song.groups[0].slideOverrides[0], false);
        overrides::setSlideEnabled(song.groups[1].slideOverrides[0], false);

        const LiveItem live = liveSong(song, {}, templateSet({t}), {});
        QCOMPARE(live.slides.size(), 1);   // one slide is both first and last
        QCOMPARE(live.slides[0].content->regions.value("credit").text, QStringLiteral("Joy — Isaac Watts\nCCLI Song # 1234567"));

        const LiveItem forEdit = liveSong(song, {}, templateSet({t}), {}, /*includeDisabled=*/true);
        QCOMPARE(forEdit.slides.size(), 3);
        QCOMPARE(forEdit.slides[0].content->regions.value("credit").text, QString());
        QVERIFY(!forEdit.slides[1].content->regions.value("credit").text.isEmpty());
        QCOMPARE(forEdit.slides[2].content->regions.value("credit").text, QString());
    }

    // In a song with a custom order for the day, the credit follows the order played.
    void theCreditFollowsTheServicesOrder()
    {
        const Template t = credited(CreditSlides::First);
        const Song song = creditedSong(t);
        ServiceItem item = songItem(song);
        item.customSequence = {"Chorus", "Verse 1"};
        const LiveItem live = liveItem(item, song, templateSet({t}), {});
        QCOMPARE(live.slides[0].slide.text, QStringLiteral("And heaven and nature sing"));
        QVERIFY(!live.slides[0].content->regions.value("credit").text.isEmpty());
        QCOMPARE(live.slides[1].content->regions.value("credit").text, QString());
    }

    // There is no credit without a region to put it in. There is also none for a song
    // without credits, such as a text item or a song from a church that doesn't use CCLI.
    void theCreditNeedsARegionAndCredits()
    {
        Template noRegion = credited(CreditSlides::First);
        noRegion.regions.removeIf([](const TextRegion &r) { return r.id == "credit"; });
        const LiveItem withoutRegion = liveSong(creditedSong(noRegion), {}, templateSet({noRegion}), "7654321");
        QVERIFY(!withoutRegion.slides[0].content->regions.contains("credit"));
        QVERIFY(withoutRegion.warnings.isEmpty());

        const Template t = credited(CreditSlides::First);
        Song plain = creditedSong(t);
        plain.credits = {};
        const LiveItem withoutCredits = liveSong(plain, {}, templateSet({t}), "7654321");
        QCOMPARE(withoutCredits.slides[0].content->regions.value("credit").text, QString());

        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.title = "Welcome";
        text.body = "Welcome!";
        text.overrides = pick(t);
        const LiveItem textItem = liveItem(text, std::nullopt, templateSet({t}), "7654321");
        QCOMPARE(textItem.slides.size(), 1);
        QCOMPARE(textItem.slides[0].content->regions.value("credit").text, QString());
    }

    // A credit line is for songs. A reading or a deck shown in a lyrics template with its credit
    // on gets none, even if its song were to carry credits.
    void onlySongItemsGetACredit()
    {
        const Template t = credited(CreditSlides::FirstAndLast);
        for (const ServiceItem::Kind kind : {ServiceItem::Kind::Scripture, ServiceItem::Kind::Presentation}) {
            ServiceItem item = scriptureItem();
            item.kind = kind;
            item.overrides = pick(t);
            const LiveItem live = liveItem(item, creditedSong(t), templateSet({t}), "7654321");
            QCOMPARE(live.templateId(), t.id);
            QVERIFY(!live.slides.isEmpty());
            for (const LiveSlide &s : live.slides)
                QCOMPARE(s.content->regions.value("credit").text, QString());
        }
    }

    // Only lyrics templates show a credit, even when another kind of template has its credit
    // settings turned on.
    void onlyALyricsTemplateShowsTheCredit()
    {
        Template t = credited(CreditSlides::First);
        QVERIFY(showsCredit(t));
        t.kind = TemplateKind::Title;
        QVERIFY(!showsCredit(t));
        const LiveItem live = liveSong(creditedSong(t), {}, templateSet({t}), "7654321");
        QCOMPARE(live.slides[0].content->regions.value("credit").text, QString());
    }

    // #180: Disabled slides are skipped in live playback, but kept when includeDisabled is true.
    void disabledSlidesAreSkippedInPlaybackButIncludedForEditing()
    {
        Song song = sample();
        song.groups[0].fitSlideOverrides();
        overrides::setSlideEnabled(song.groups[0].slideOverrides[0], false);

        const LiveItem fromItem = liveItem(songItem(song), song, templateSet({}), {});
        QCOMPARE(fromItem.slides.size(), 2);
        QCOMPARE(fromItem.slides[0].slide.text, QStringLiteral("Let earth receive"));
        QCOMPARE(fromItem.slides[1].slide.text, QStringLiteral("And heaven and nature sing"));

        const LiveItem fromLib = liveSong(song, {}, templateSet({}), {});
        QCOMPARE(fromLib.slides.size(), 2);
        QCOMPARE(fromLib.slides[0].slide.text, QStringLiteral("Let earth receive"));

        const LiveItem forEdit = liveSong(song, {}, templateSet({}), {}, /*includeDisabled=*/true);
        QCOMPARE(forEdit.slides.size(), 3);
        QVERIFY(!forEdit.slides[0].enabled);
        QVERIFY(forEdit.slides[1].enabled);
        QVERIFY(forEdit.slides[2].enabled);
    }

    // Show mode lists a disabled slide in its place, marked disabled (#533). The other slides are the
    // live item's slides unchanged, so a tile shows what goes on air.
    void shownSlidesPutDisabledSlidesBackInPlace()
    {
        Song song = sample();
        song.groups[0].fitSlideOverrides();
        song.groups[1].fitSlideOverrides();
        overrides::setSlideEnabled(song.groups[0].slideOverrides[1], false);
        overrides::setSlideEnabled(song.groups[1].slideOverrides[0], false);
        const TemplateSet templates = templateSet({});

        LiveItem live = liveItem(songItem(song), song, templates, {});
        QCOMPARE(live.slides.size(), 1);
        live.slides[0].notes = QStringLiteral("as on air");
        const QList<LiveSlide> shown = shownSlides(live);
        QCOMPARE(shown.size(), 3);
        QCOMPARE(shown[0], live.slides[0]);
        QCOMPARE(shown[1].slide.text, QStringLiteral("Let earth receive"));
        QVERIFY(!shown[1].enabled);
        QVERIFY(shown[1].content);
        QCOMPARE(shown[2].slide.text, QStringLiteral("And heaven and nature sing"));   // last, after every live slide
        QVERIFY(!shown[2].enabled);

        // A library song works the same way.
        QCOMPARE(shownSlides(liveSong(song, {}, templates, {})).size(), 3);
        // Edit's preview already has its disabled slides among its slides.
        QCOMPARE(shownSlides(liveSong(song, {}, templates, {}, /*includeDisabled=*/true)).size(), 3);
        // With nothing disabled, Show mode lists the live slides alone.
        const LiveItem plain = liveItem(songItem(sample()), sample(), templates, {});
        QCOMPARE(shownSlides(plain), plain.slides);
    }

    // Show mode shows a disabled slide with its own template (#533). The slide doesn't go live, so
    // that template stays out of the item's templates and the journal's. The slide's problems aren't
    // the item's either.
    void aDisabledSlidesTemplateStaysOutOfTheItem()
    {
        const Template georgia = named("Georgia");
        Song song = sample();
        song.groups[0].fitSlideOverrides();
        overrides::setSlideEnabled(song.groups[0].slideOverrides[1], false);
        overrides::setTemplate(song.groups[0].slideOverrides[1], georgia.id);
        overrides::setSlideEnabled(song.groups[0].slideOverrides[0], false);
        overrides::setTemplate(song.groups[0].slideOverrides[0], QUuid::createUuid());   // not in the library

        const LiveItem live = liveItem(songItem(song), song, templateSet({georgia}), {});
        QVERIFY(live.slideTmpls.isEmpty());
        QVERIFY(live.warnings.isEmpty());
        QVERIFY(!live.templateFellBack);
        const QList<LiveSlide> shown = shownSlides(live);
        QCOMPARE(shown[1].content->regions.value("main").style.fontFamily, QStringLiteral("Georgia"));
    }

    // #180: Per-slide background wins over group & song defaults while service item override stays top.
    void perSlideBackgroundOverridesGroupAndSongDefaults()
    {
        const QUuid songBg = QUuid::createUuid();
        const QUuid groupBg = QUuid::createUuid();
        const QUuid slideBg = QUuid::createUuid();
        const QUuid itemBg = QUuid::createUuid();

        Song song = sample();
        song.defaultBackground = BackgroundRef::media(songBg);
        song.groups[1].defaultBackground = BackgroundRef::media(groupBg);
        song.groups[0].fitSlideOverrides();
        song.groups[1].fitSlideOverrides();
        overrides::setBackground(song.groups[0].slideOverrides[1], BackgroundRef::media(slideBg));
        overrides::setBackground(song.groups[1].slideOverrides[0], BackgroundRef::media(slideBg));

        auto backgrounds = [](const LiveItem &live) {
            QList<QUuid> out;
            for (const LiveSlide &s : live.slides)
                out << (s.background ? s.background->background.mediaAsset() : QUuid());
            return out;
        };

        // Without an item background override, slide > group > song.
        QCOMPARE(backgrounds(liveSong(song, {}, templateSet({}), {})), (QList<QUuid>{songBg, slideBg, slideBg}));
        QCOMPARE(backgrounds(liveItem(songItem(song), song, templateSet({}), {})), (QList<QUuid>{songBg, slideBg, slideBg}));

        // Service item override still wins on every slide of the item.
        QJsonObject itemOv;
        overrides::setBackground(itemOv, BackgroundRef::media(itemBg));
        QCOMPARE(backgrounds(liveItem(songItem(song, itemOv), song, templateSet({}), {})), (QList<QUuid>{itemBg, itemBg, itemBg}));
    }

    // A solid color (#399) is chosen in the same precedence order as a media asset: item, slide,
    // group, song.
    void aSolidColorIsABackgroundLikeAnAsset()
    {
        const BackgroundRef navy = BackgroundRef::solid("#000080"), red = BackgroundRef::solid("#CC0000"),
                            white = BackgroundRef::solid("#FFFFFF");
        Song song = sample();
        song.defaultBackground = navy;
        song.groups[1].defaultBackground = red;
        song.groups[0].fitSlideOverrides();
        overrides::setBackground(song.groups[0].slideOverrides[1], white);
        auto backgrounds = [](const LiveItem &live) {
            QList<BackgroundRef> out;
            for (const LiveSlide &s : live.slides)
                out << (s.background ? s.background->background : BackgroundRef());
            return out;
        };
        QCOMPARE(backgrounds(liveItem(songItem(song), song, templateSet({}), {})),
                 (QList<BackgroundRef>{navy, white, red}));

        QJsonObject itemOv;
        overrides::setBackground(itemOv, red);
        QCOMPARE(itemOv.value("background").toString(), QStringLiteral("#CC0000"));
        QCOMPARE(backgrounds(liveItem(songItem(song, itemOv), song, templateSet({}), {})),
                 (QList<BackgroundRef>{red, red, red}));
        QVERIFY(liveItem(songItem(song, itemOv), song, templateSet({}), {}).slides[0].background->own());
    }

    // A slide's background records whether it is set on the slide itself or on its service item,
    // since Show mode's tiles draw only those (#513). One inherited from the group or the song isn't.
    void aSlideBackgroundSaysWhetherItsTheSlidesOwn()
    {
        Song song = sample();
        song.defaultBackground = BackgroundRef::media(QUuid::createUuid());
        song.groups[1].defaultBackground = BackgroundRef::media(QUuid::createUuid());
        song.groups[0].fitSlideOverrides();
        overrides::setBackground(song.groups[0].slideOverrides[1], song.defaultBackground);   // same asset as inherited

        auto own = [](const LiveItem &live) {
            QList<bool> out;
            for (const LiveSlide &s : live.slides)
                out << (s.background && s.background->own());
            return out;
        };
        QCOMPARE(own(liveItem(songItem(song), song, templateSet({}), {})), (QList<bool>{false, true, false}));
        QJsonObject itemOv;
        overrides::setBackground(itemOv, BackgroundRef::media(QUuid::createUuid()));
        QCOMPARE(own(liveItem(songItem(song, itemOv), song, templateSet({}), {})), (QList<bool>{true, true, true}));
    }

    // The operator's tiles read a slide's label (#405) from the song. A blank step that the service's
    // sequence adds has no label.
    void slideLabelsAreReadFromTheSong()
    {
        Song song = sample();
        song.groups[0].fitSlideOverrides();
        const overrides::SlideLabelRef label{QUuid::createUuid(), QStringLiteral("Repeat")};
        QCOMPARE(overrides::setSlideLabel(song.groups[0].slideOverrides[0], label), QString());
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Song;
        item.customSequence = {QStringLiteral("Instrumental"), song.groups[0].label};
        const LiveItem live = liveItem(item, song, templateSet({}), {});
        QVERIFY(live.slides.size() > 1);
        QCOMPARE(songSlideFields(live, live.slides[0], song.id)["label"].toMap(), QVariantMap());
        QCOMPARE(songSlideFields(live, live.slides[1], song.id)["label"].toMap(),
                 (QVariantMap{{"id", label.id.toString(QUuid::WithoutBraces)}, {"name", label.name}}));

        // A slide whose override is too large to show has no label either.
        song.groups[0].slideOverrides[0]["future"] = QString(songlimits::kSlideOverrideBytes, 'a');
        const LiveItem large = liveItem(item, song, templateSet({}), {});
        QCOMPARE(songSlideFields(large, large.slides[1], song.id)["label"].toMap(), QVariantMap());
    }

    // #180: Slide notes from slideOverrides reach LiveSlide::notes for the Stage Display.
    void slideNotesReachLiveSlide()
    {
        Song song = sample();
        song.groups[0].fitSlideOverrides();
        QCOMPARE(overrides::setSlideNotes(song.groups[0].slideOverrides[0], QStringLiteral("Soft pads only")), QString());

        const LiveItem live = liveItem(songItem(song), song, templateSet({}), {});
        QCOMPARE(live.slides[0].notes, QStringLiteral("Soft pads only"));
        QCOMPARE(live.slides[1].notes, QString());
    }

    // A song's group starts at a new group or at a repeat of the same group, and the grids put
    // the group's hot key on that start tile (#429). If the first slide is skipped, the start
    // moves to the next slide.
    void slideMapsMarkWhereEachGroupStarts()
    {
        const QUuid verse = QUuid::createUuid(), chorus = QUuid::createUuid();
        auto slide = [](QUuid group, int step, int indexInGroup) {
            return LiveSlide{SongSlide{QStringLiteral("x"), group, {}, {}, step, indexInGroup, 2, {}}, {}};
        };
        const QList<LiveSlide> slides{slide(verse, 0, 1), slide(chorus, 1, 0), slide(chorus, 1, 1),
                                      slide(chorus, 2, 0), slide(verse, 3, 0)};
        auto starts = [&](bool songGroups) {
            QList<bool> out;
            for (const QVariant &map : slideMaps(slides, songGroups))
                out << map.toMap().value("groupStart").toBool();
            return out;
        };
        QCOMPARE(starts(true), (QList<bool>{true, true, false, true, true}));
        // Scripture and media groups are named for the reading or the file, so they get no badges.
        QCOMPARE(starts(false), (QList<bool>{false, false, false, false, false}));
    }

    // Show mode's tiles count live slides as goto_slide and the NEXT mark do (#533). A disabled slide
    // has no live index, and the slides after it are numbered as if it weren't there. A group's hot
    // key takes the group's first enabled slide live, so that slide's tile shows the key.
    void slideMapsCountOnlyEnabledSlidesLive()
    {
        const QUuid verse = QUuid::createUuid(), chorus = QUuid::createUuid();
        auto slide = [](QUuid group, int step, int indexInGroup, bool enabled) {
            LiveSlide l{SongSlide{QStringLiteral("x"), group, {}, {}, step, indexInGroup, 2, {}}, {}};
            l.enabled = enabled;
            return l;
        };
        const QList<LiveSlide> slides{slide(verse, 0, 0, false), slide(verse, 0, 1, true),
                                      slide(chorus, 1, 0, false), slide(chorus, 1, 1, true)};
        QList<int> liveIndexes;
        QList<bool> starts;
        for (const QVariant &map : slideMaps(slides, true)) {
            liveIndexes << map.toMap().value("liveIndex").toInt();
            starts << map.toMap().value("groupStart").toBool();
        }
        QCOMPARE(liveIndexes, (QList<int>{-1, 0, -1, 1}));
        QCOMPARE(starts, (QList<bool>{false, true, false, true}));
    }

    // The background a slide shows on an output with no background up (#407) is the slide's own
    // background, else the service's default with the given transition. The output and Show mode's
    // tiles both use this rule.
    void aSlideShowsItsOwnBackgroundElseTheServiceDefault()
    {
        const QUuid groupBg = QUuid::createUuid(), serviceBg = QUuid::createUuid();
        Template t = named("Avenir");
        t.transitions.background = {TransitionKind::Fade, 700};
        Song song = sample();
        song.defaultTemplate = t.id;
        song.groups[1].defaultBackground = BackgroundRef::media(groupBg);
        const LiveItem live = liveItem(songItem(song), song, templateSet({t}), {});
        const Transition cut{TransitionKind::Cut, 0};

        QCOMPARE(backgroundOrDefault(live.slides[0], BackgroundRef::media(serviceBg), cut),
                 (SlideBackground{BackgroundRef::media(serviceBg), cut, SlideBackground::Source::Service}));
        QCOMPARE(backgroundOrDefault(live.slides[2], BackgroundRef::media(serviceBg), cut),
                 (SlideBackground{BackgroundRef::media(groupBg), Transition{TransitionKind::Fade, 700}, SlideBackground::Source::Group}));
        QCOMPARE(backgroundOrDefault(live.slides[0], {}, cut), std::nullopt);
        QCOMPARE(backgroundOrDefault(live.slides[2], {}, cut)->background.mediaAsset(), groupBg);
    }

    // #535: the template's background shows when the item, slide, group and song set none. It
    // comes with the template's background transition, and isn't the slide's own (#513).
    void theTemplatesBackgroundComesAfterTheSongs()
    {
        const BackgroundRef tmplBg = BackgroundRef::solid("#112233"), songBg = BackgroundRef::media(QUuid::createUuid()),
                            groupBg = BackgroundRef::media(QUuid::createUuid()), slideBg = BackgroundRef::solid("#445566"),
                            itemBg = BackgroundRef::media(QUuid::createUuid());
        Template t = named("Avenir");
        t.transitions.background = {TransitionKind::Fade, 700};
        t.background = tmplBg;
        Song song = sample();
        song.defaultTemplate = t.id;
        auto backgrounds = [&](const Song &s, const QJsonObject &itemOverrides = {}) {
            QList<BackgroundRef> out;
            for (const LiveSlide &slide : liveItem(songItem(s, itemOverrides), s, templateSet({t}), {}).slides)
                out << (slide.background ? slide.background->background : BackgroundRef());
            return out;
        };

        const LiveItem live = liveItem(songItem(song), song, templateSet({t}), {});
        QCOMPARE(live.slides[0].background, (SlideBackground{tmplBg, Transition{TransitionKind::Fade, 700}, SlideBackground::Source::Template}));
        QVERIFY(!live.slides[0].background->own());
        QCOMPARE(backgrounds(song), (QList<BackgroundRef>{tmplBg, tmplBg, tmplBg}));

        song.groups[1].defaultBackground = groupBg;
        QCOMPARE(backgrounds(song), (QList<BackgroundRef>{tmplBg, tmplBg, groupBg}));
        song.defaultBackground = songBg;
        QCOMPARE(backgrounds(song), (QList<BackgroundRef>{songBg, songBg, groupBg}));
        song.groups[0].fitSlideOverrides();
        overrides::setBackground(song.groups[0].slideOverrides[1], slideBg);
        QCOMPARE(backgrounds(song), (QList<BackgroundRef>{songBg, slideBg, groupBg}));
        QJsonObject itemOverrides;
        overrides::setBackground(itemOverrides, itemBg);
        QCOMPARE(backgrounds(song, itemOverrides), (QList<BackgroundRef>{itemBg, itemBg, itemBg}));

        // The service's default only fills a slide with no background, so the template's wins.
        const Transition cut{TransitionKind::Cut, 0};
        QCOMPARE(backgroundOrDefault(live.slides[0], BackgroundRef::media(QUuid::createUuid()), cut)->background, tmplBg);
    }

    // A text item and a reading take their own template's background too.
    void aTextItemAndAReadingShowTheirTemplatesBackground()
    {
        Template title = named("Title card");
        title.kind = TemplateKind::Title;
        title.background = BackgroundRef::solid("#101010");
        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.body = "Welcome!";
        overrides::setTemplate(text.overrides, title.id);
        QCOMPARE(liveItem(text, std::nullopt, templateSet({title}), {}).slides[0].background->background, title.background);

        Template scripture = builtInScriptureTemplate();
        scripture.id = QUuid::createUuid();
        scripture.background = BackgroundRef::solid("#202020");
        ServiceItem reading = scriptureItem();
        overrides::setTemplate(reading.overrides, scripture.id);
        const LiveItem live = liveItem(reading, scriptureSong(), templateSet({scripture}), {});
        QVERIFY(!live.slides.isEmpty());
        for (const LiveSlide &s : live.slides)
            QCOMPARE(s.background->background, scripture.background);
    }

    // A media item is its own background, whatever its template sets.
    void aMediaItemIgnoresItsTemplatesBackground()
    {
        Template t = named("Avenir");
        t.background = BackgroundRef::solid("#112233");
        ServiceItem media;
        media.id = QUuid::createUuid();
        media.kind = ServiceItem::Kind::Media;
        media.ref = QUuid::createUuid();
        overrides::setTemplate(media.overrides, t.id);
        QCOMPARE(liveItem(media, std::nullopt, templateSet({t}), {}).slides[0].background->background,
                 BackgroundRef::media(media.ref));
    }

    // A template that isn't in the library falls back to the built-in, which has no background.
    void aMissingTemplateShowsNoTemplateBackground()
    {
        Template t = named("Avenir");
        t.background = BackgroundRef::solid("#112233");
        Song song = sample();
        song.defaultTemplate = t.id;
        const LiveItem live = liveItem(songItem(song), song, templateSet({}), {});
        QVERIFY(live.templateFellBack);
        QVERIFY(!live.slides[0].background);
    }

    // A presentation item (#345) shows its deck's slides. Each slide is an image on the content
    // layer with no text and no background, so the background layer doesn't change.
    // A deck's slides leave the background layer alone (#345), even in a template with a
    // background (#535): it would play behind an opaque slide and show around a 4:3 one.
    void aPresentationItemIgnoresItsTemplatesBackground()
    {
        QTemporaryDir media;
        const QString one = QString(64, 'a');
        Presentation deck;
        deck.id = QUuid::createUuid();
        deck.slides = {{one, mediaFileFor(one, "png"), {1920, 1080}}};
        Template t = named("Avenir");
        t.background = BackgroundRef::media(QUuid::createUuid());
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Presentation;
        item.title = "Sermon";
        item.ref = deck.id;
        overrides::setTemplate(item.overrides, t.id);

        const LiveItem live = liveItem(item, presentationSong(item, deck, media.path()), templateSet({t}), {});
        QCOMPARE(live.tmpl.id, t.id);
        QCOMPARE(live.slides.size(), 1);
        QVERIFY(!live.slides[0].background);
    }

    void aPresentationItemShowsOneImagePerSlide()
    {
        QTemporaryDir media;
        const QString one = QString(64, 'a'), two = QString(64, 'b');
        Presentation deck;
        deck.id = QUuid::createUuid();
        deck.slides = {{one, mediaFileFor(one, "png"), {1920, 1080}}, {two, mediaFileFor(two, "png"), {1920, 1080}}};
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Presentation;
        item.title = "Sermon";
        item.ref = deck.id;

        const Song song = presentationSong(item, deck, media.path());
        const LiveItem live = liveItem(item, song, templateSet({}), {});
        QVERIFY(live.error.isEmpty());
        QCOMPARE(live.slides.size(), 2);
        const QString root = QFileInfo(media.path()).canonicalFilePath();
        QCOMPARE(live.slides[0].content->image, QDir(root).filePath(deck.slides[0].file));
        QCOMPARE(live.slides[1].content->image, QDir(root).filePath(deck.slides[1].file));
        QCOMPARE(live.slides[0].content->regions.value("main").text, QString());
        QVERIFY(!live.slides[0].background);
        QCOMPARE(live.slides[1].slide.groupLabel, QStringLiteral("Sermon"));
        QCOMPARE(live.song.title, QStringLiteral("Sermon"));
        QCOMPARE(liveItem(item, live.song, templateSet({}), {}), live);   // recovery renders it the same

        // A slide whose row has no valid file keeps its place and shows nothing.
        deck.slides[0].file.clear();
        const LiveItem blank = liveItem(item, presentationSong(item, deck, media.path()), templateSet({}), {});
        QCOMPARE(blank.slides.size(), 2);
        QCOMPARE(blank.slides[0].content->image, QString());

        // Once its presentation is gone from the library, the item shows nothing.
        QVERIFY(liveItem(item, std::nullopt, templateSet({}), {}).slides.isEmpty());
    }

    // A presentation slide's speaker notes reach its live slide (#346), so the stage display's
    // notes region shows them as it shows a song slide's notes. Recovery's copy of the song,
    // which the journal saves as song JSON, keeps them.
    void aPresentationSlidesNotesGoLiveWithIt()
    {
        QTemporaryDir media;
        const QString one = QString(64, 'a'), two = QString(64, 'b');
        Presentation deck;
        deck.id = QUuid::createUuid();
        deck.slides = {{one, mediaFileFor(one, "png"), {1920, 1080}, "Tell the story"},
                       {two, mediaFileFor(two, "png"), {1920, 1080}, {}}};
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Presentation;
        item.title = "Sermon";
        item.ref = deck.id;

        const LiveItem live = liveItem(item, presentationSong(item, deck, media.path()), templateSet({}), {});
        QCOMPARE(live.slides.size(), 2);
        QCOMPARE(live.slides[0].notes, QStringLiteral("Tell the story"));
        QCOMPARE(live.slides[1].notes, QString());

        const SongJsonResult recovered = songFromJson(songToJson(live.song));
        QVERIFY(recovered.song);
        QCOMPARE(liveItem(item, *recovered.song, templateSet({}), {}).slides[0].notes, QStringLiteral("Tell the story"));
    }

    // Deck notes longer than the slide-notes limit are cut to it, since typed notes can't exceed it either.
    void aPresentationSlidesLongNotesAreCutAtTheNotesLimit()
    {
        const QString one = QString(64, 'a');
        Presentation deck;
        deck.slides = {{one, mediaFileFor(one, "png"), {1920, 1080}, QString(5000, 'x')}};
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Presentation;
        const LiveItem live = liveItem(item, presentationSong(item, deck, QDir::tempPath()), templateSet({}), {});
        QCOMPARE(live.slides.value(0).notes, QString(2000, 'x'));
    }

    // Lyrics never have an image, so a song slide's content has none.
    void aSongSlideHasNoImage()
    {
        const LiveItem live = liveSong(sample(), {}, templateSet({}), {});
        QCOMPARE(live.slides[0].content->image, QString());
        QVERIFY(live.slides[0].content->imageUrl().isEmpty());
    }

    // #385: a slide rendered with a lower-third template populates LiveSlide::lowerThird instead of
    // content and ignores any template background, while previews still read previewContent().
    void aLowerThirdTemplateRendersIntoTheLowerThirdLayer()
    {
        Template lt = builtInLowerThirdTemplate();
        lt.id = QUuid::createUuid();
        lt.name = QStringLiteral("Speaker Name");
        lt.background = BackgroundRef::solid("#112233");   // ignored for lower thirds

        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.title = QStringLiteral("Speaker");
        text.body = QStringLiteral("Pastor Jane Doe");
        overrides::setTemplate(text.overrides, lt.id);

        const LiveItem live = liveItem(text, std::nullopt, templateSet({lt}), {});
        QVERIFY(live.error.isEmpty());
        QVERIFY(live.warnings.isEmpty());
        QCOMPARE(live.slides.size(), 1);
        QVERIFY(!live.slides[0].content);
        QVERIFY(live.slides[0].lowerThird);
        QVERIFY(!live.slides[0].background);
        QCOMPARE(live.slides[0].lowerThird->regions.value("main").text, QStringLiteral("Pastor Jane Doe"));
        QCOMPARE(live.slides[0].previewContent(), *live.slides[0].lowerThird);

        const QVariantList maps = slideMaps(live.slides, false);
        QCOMPARE(maps.size(), 1);
        const Content preview = maps[0].toMap().value("content").value<Content>();
        QCOMPARE(preview, *live.slides[0].lowerThird);

        // Even if a song slide uses a lower-third template with credits set, placeCredit doesn't crash.
        Song song = creditedSong(lt);
        const LiveItem songLive = liveSong(song, {}, templateSet({lt}), "7654321");
        QVERIFY(!songLive.slides.isEmpty());
        QVERIFY(!songLive.slides[0].content);
        QVERIFY(songLive.slides[0].lowerThird);
    }

    // #387: a lower-third slide inherits its template's route unless the item overrides it.
    void lowerThirdRouteFollowsTemplateAndItemOverride()
    {
        Template lt = builtInLowerThirdTemplate();
        lt.id = QUuid::createUuid();
        lt.name = QStringLiteral("Stream Only");
        lt.lowerThirdRoute = LowerThirdRoute::Livestream;

        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.title = QStringLiteral("Speaker");
        text.body = QStringLiteral("Pastor Jane Doe");
        overrides::setTemplate(text.overrides, lt.id);

        const LiveItem fromTemplate = liveItem(text, std::nullopt, templateSet({lt}), {});
        QVERIFY(fromTemplate.warnings.isEmpty());
        QCOMPARE(fromTemplate.slides[0].lowerThird->route, LowerThirdRoute::Livestream);
        QVERIFY(!fromTemplate.slides[0].lowerThird->showsOnMain());
        QVERIFY(fromTemplate.slides[0].lowerThird->showsOnLivestream());

        overrides::setLowerThirdRoute(text.overrides, LowerThirdRoute::Main);
        const LiveItem fromItem = liveItem(text, std::nullopt, templateSet({lt}), {});
        QVERIFY(fromItem.warnings.isEmpty());
        QCOMPARE(fromItem.slides[0].lowerThird->route, LowerThirdRoute::Main);
        QVERIFY(fromItem.slides[0].lowerThird->showsOnMain());
        QVERIFY(!fromItem.slides[0].lowerThird->showsOnLivestream());

        text.overrides["lowerThirdRoute"] = "invalid";
        const LiveItem badOverride = liveItem(text, std::nullopt, templateSet({lt}), {});
        QCOMPARE(badOverride.warnings.size(), 1);
        QCOMPARE(badOverride.slides[0].lowerThird->route, LowerThirdRoute::Livestream);
    }
};

QTEST_GUILESS_MAIN(LiveItemTest)
#include "tst_liveitem.moc"

#include "live/liveitem.h"
#include "template/overrides.h"

#include <QJsonDocument>
#include <QtTest>

using namespace visualis;

namespace {

// JSON written with single quotes, so it reads in a C++ string.
QJsonObject parse(const char *json)
{
    return QJsonDocument::fromJson(QByteArray(json).replace('\'', '"')).object();
}

Song oneSlideSong(const QUuid &tmpl)
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Song";
    s.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {"one", "two"}}};
    s.defaultTemplate = tmpl;
    return s;
}

} // namespace

class OverridesTest : public QObject
{
    Q_OBJECT

private slots:
    void settingThenResettingGivesBackTheOriginal()
    {
        const QJsonObject original = parse("{'regions': {'main': {'color': '#ffcc00'}}}");
        QJsonObject o = original;
        QCOMPARE(overrides::setProperty(o, "main", "maxSize", 0.07), QString());
        QCOMPARE(overrides::setProperty(o, "main", "frame.y", 0.6), QString());
        QCOMPARE(o, parse("{'regions': {'main': {'color': '#ffcc00', 'maxSize': 0.07, 'frame': {'y': 0.6}}}}"));
        overrides::resetProperty(o, "main", "maxSize");
        overrides::resetProperty(o, "main", "frame.y");
        QCOMPARE(o, original);

        QJsonObject empty;
        QCOMPARE(overrides::setProperty(empty, "main", "weight", 700), QString());
        overrides::resetProperty(empty, "main", "weight");
        QCOMPARE(empty, QJsonObject());   // no empty "regions" left behind
    }

    void resettingANestedPropertyKeepsItsSiblingsAndPrunesWhenEmpty()
    {
        QJsonObject o = parse("{'regions': {'main': {'shadow': {'opacity': 0.5, 'color': '#102030'}}}}");
        overrides::resetProperty(o, "main", "shadow.opacity");
        QCOMPARE(o, parse("{'regions': {'main': {'shadow': {'color': '#102030'}}}}"));
        overrides::resetProperty(o, "main", "shadow.color");
        QCOMPARE(o, QJsonObject());
    }

    void anInvalidValueIsRefusedAndNothingChanges()
    {
        const QJsonObject original = parse("{'regions': {'main': {'color': '#ffcc00'}}}");
        QJsonObject o = original;
        QVERIFY(!overrides::setProperty(o, "main", "color", "yellow").isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "shadow.opacity", 2).isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "weight", 2.5).isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "fontSize", 12).isEmpty());       // not a property
        QVERIFY(!overrides::setProperty(o, "main", "shadow", QJsonObject{}).isEmpty());   // not a single property
        QVERIFY(!overrides::setProperty(o, "", "color", "#000000").isEmpty());       // no region
        QCOMPARE(o, original);
        const QString why = overrides::setProperty(o, "main", "maxSize", -1);
        QVERIFY2(why.contains("maxSize"), qPrintable(why));
    }

    void unknownKeysSurviveEveryEdit()
    {
        QJsonObject o = parse("{'later': 1, 'regions': {'main': {'glow': true, 'shadow': {'spread': 2}}, 'other': {'x': 1}}}");
        QCOMPARE(overrides::setProperty(o, "main", "shadow.opacity", 0.5), QString());
        overrides::resetProperty(o, "main", "shadow.opacity");
        overrides::setTemplate(o, QUuid::createUuid());
        overrides::setTemplate(o, QUuid());
        QCOMPARE(o, parse("{'later': 1, 'regions': {'main': {'glow': true, 'shadow': {'spread': 2}}, 'other': {'x': 1}}}"));
        overrides::setTransition(o, parse("{'kind': 'fade', 'ms': 400}"));
        overrides::resetAll(o);
        QCOMPARE(o, parse("{'later': 1}"));

        QJsonObject t = parse("{'transition': {'kind': 'cut', 'ms': 0, 'easing': 'outCubic'}}");
        QCOMPARE(overrides::setTransition(t, parse("{'kind': 'fade', 'ms': 500}")), QString());
        QCOMPARE(t, parse("{'transition': {'kind': 'fade', 'ms': 500, 'easing': 'outCubic'}}"));
    }

    void overriddenPropertiesListsExactlyWhatWasSet()
    {
        QJsonObject o;
        QVERIFY(overrides::overriddenProperties(o, "main").isEmpty());
        overrides::setProperty(o, "main", "color", "#ff0000");
        overrides::setProperty(o, "main", "shadow.opacity", 0.2);
        overrides::setProperty(o, "main", "frame.x", 0.1);
        overrides::setProperty(o, "other", "weight", 300);
        QCOMPARE(overrides::overriddenProperties(o, "main"), (QStringList{"color", "frame.x", "shadow.opacity"}));
        QCOMPARE(overrides::overriddenProperties(o, "other"), QStringList{"weight"});
        QCOMPARE(overrides::propertyCount(o), 4);   // in every region
        overrides::setTransition(o, parse("{'kind': 'cut'}"));
        QCOMPARE(overrides::propertyCount(o), 5);   // and the transition
        overrides::setTemplate(o, QUuid::createUuid());
        QCOMPARE(overrides::propertyCount(o), 6);   // and a template of its own (#531)
        overrides::setTemplate(o, QUuid());
        QCOMPARE(overrides::propertyCount(o), 5);
        // Unknown keys stored alongside aren't properties.
        o = parse("{'regions': {'main': {'glow': true, 'shadow': {'spread': 2, 'blur': 0.1}}}}");
        QCOMPARE(overrides::overriddenProperties(o, "main"), QStringList{"shadow.blur"});
    }

    void templateIsSetAndResetOnItsOwn()
    {
        QJsonObject o = parse("{'regions': {'main': {'color': '#ffcc00'}}}");
        const QUuid id = QUuid::createUuid();
        overrides::setTemplate(o, id);
        QCOMPARE(overrideTemplateId(o), id);
        overrides::setTemplate(o, QUuid());   // none: back to the default
        QCOMPARE(o, parse("{'regions': {'main': {'color': '#ffcc00'}}}"));
    }

    // #99: an item's background, by media asset id. Not style, so resetting the style keeps it.
    void aBackgroundIsSetAndResetOnItsOwn()
    {
        const QJsonObject original = parse("{'regions': {'main': {'color': '#ffcc00'}}, 'glow': true}");
        QJsonObject o = original;
        QVERIFY(overrideBackground(o).mediaAsset().isNull());
        const QUuid asset = QUuid::createUuid();
        overrides::setBackground(o, BackgroundRef::media(asset));
        QCOMPARE(overrideBackground(o).mediaAsset(), asset);
        overrides::resetAll(o);
        QCOMPARE(overrideBackground(o).mediaAsset(), asset);
        QCOMPARE(o, (QJsonObject{{"glow", true}, {"background", asset.toString(QUuid::WithoutBraces)}}));
        overrides::setBackground(o, BackgroundRef());
        QCOMPARE(o, parse("{'glow': true}"));
    }

    void aTransitionIsSetAndResetOnItsOwn()
    {
        const QJsonObject original = parse("{'regions': {'main': {'color': '#ffcc00'}}}");
        QJsonObject o = original;
        QVERIFY(!overrides::overridesTransition(o));
        QCOMPARE(overrides::setTransition(o, parse("{'kind': 'fade', 'ms': 450}")), QString());
        QVERIFY(overrides::overridesTransition(o));
        QCOMPARE(o, parse("{'regions': {'main': {'color': '#ffcc00'}}, 'transition': {'kind': 'fade', 'ms': 450}}"));
        overrides::resetTransition(o);
        QCOMPARE(o, original);
    }

    void anInvalidTransitionIsRefused()
    {
        QJsonObject o;
        QVERIFY(!overrides::setTransition(o, parse("{'kind': 'fade', 'ms': -1}")).isEmpty());
        QVERIFY(!overrides::setTransition(o, parse("{'kind': 'wipe'}")).isEmpty());   // not a kind this version has
        const QString why = overrides::setTransition(o, parse("{'ms': 60000}"));
        QVERIFY2(why.contains("ms"), qPrintable(why));
        QCOMPARE(o, QJsonObject());
    }

    // #96: a slide's text transition is the template's unless the slide overrides it.
    void theSlidesTransitionOverridesTheTemplates()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.name = "Ours";
        t.transitions.content = {TransitionKind::Fade, 400};
        Song song = oneSlideSong(t.id);
        song.groups[0].fitSlideOverrides();
        QCOMPARE(overrides::setTransition(song.groups[0].slideOverrides[1], parse("{'kind': 'cut', 'ms': 300}")), QString());

        auto transition = [&](int slide) { return liveSong(song, {}, templateSet({t}), {}).slides[slide].content->transition; };
        QCOMPARE(transition(0), (Transition{TransitionKind::Fade, 400}));
        QCOMPARE(transition(1), (Transition{TransitionKind::Cut, 300}));

        t.transitions.content = {TransitionKind::Fade, 800};
        QCOMPARE(transition(0), (Transition{TransitionKind::Fade, 800}));   // follows
        QCOMPARE(transition(1), (Transition{TransitionKind::Cut, 300}));    // sticks

        overrides::resetTransition(song.groups[0].slideOverrides[1]);
        QCOMPARE(transition(1), (Transition{TransitionKind::Fade, 800}));
    }

    void aBadTransitionOverrideIsReportedAndTheRestApplies()
    {
        const Transition fade{TransitionKind::Fade, 400};
        QStringList warnings;
        // A length alone keeps the kind; a bad length keeps the one below it.
        QCOMPARE(effectiveTransition(fade, {parse("{'transition': {'ms': 250}}")}, &warnings), (Transition{TransitionKind::Fade, 250}));
        QVERIFY(warnings.isEmpty());
        QCOMPARE(effectiveTransition(fade, {parse("{'transition': {'kind': 'cut', 'ms': -5}}")}, &warnings),
                 (Transition{TransitionKind::Cut, 400}));
        QCOMPARE(warnings.size(), 1);
        // A kind this version doesn't know cuts, as in a template.
        QCOMPARE(effectiveTransition(fade, {parse("{'transition': {'kind': 'dissolve'}}")}, &warnings).kind, TransitionKind::Cut);
        QCOMPARE(warnings.size(), 2);
        QCOMPARE(effectiveTransition(fade, {parse("{'transition': 3}")}, &warnings), fade);
        QCOMPARE(warnings.size(), 3);
    }

    // The renderer reads what the module writes; everything not overridden follows the template.
    void anOverrideShowsAndTheRestFollowsTheTemplate()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.name = "Ours";
        Song song = oneSlideSong(t.id);
        song.groups[0].fitSlideOverrides();
        QCOMPARE(overrides::setProperty(song.groups[0].slideOverrides[1], "main", "color", "#ffcc00"), QString());

        auto style = [&](int slide) {
            return liveSong(song, {}, templateSet({t}), {}).slides[slide].content->regions["main"].style;
        };
        QCOMPARE(style(1).color, QStringLiteral("#ffcc00"));
        QCOMPARE(style(0).color, QStringLiteral("#ffffff"));

        t.regions[0].style.color = "#00ff00";
        t.regions[0].style.fontFamily = "Georgia";
        QCOMPARE(style(1).color, QStringLiteral("#ffcc00"));       // sticks
        QCOMPARE(style(1).fontFamily, QStringLiteral("Georgia"));  // follows
        QCOMPARE(style(0).color, QStringLiteral("#00ff00"));

        overrides::resetProperty(song.groups[0].slideOverrides[1], "main", "color");
        QCOMPARE(style(1).color, QStringLiteral("#00ff00"));       // reset: the template's again
    }

    // #180: Extended typography & box fill paths work through overrides::setProperty/resetProperty.
    void extendedTypographyAndBoxFillOverrides()
    {
        QJsonObject o;
        QCOMPARE(overrides::setProperty(o, "main", "italic", true), QString());
        QCOMPARE(overrides::setProperty(o, "main", "underline", true), QString());
        QCOMPARE(overrides::setProperty(o, "main", "strikeout", true), QString());
        QCOMPARE(overrides::setProperty(o, "main", "capitalization", "all_caps"), QString());
        QCOMPARE(overrides::setProperty(o, "main", "align", "justify"), QString());
        QCOMPARE(overrides::setProperty(o, "main", "letterSpacing", 0.15), QString());
        QCOMPARE(overrides::setProperty(o, "main", "opacity", 0.7), QString());
        QCOMPARE(overrides::setProperty(o, "main", "fill.enabled", true), QString());
        QCOMPARE(overrides::setProperty(o, "main", "fill.color", "#112233"), QString());
        QCOMPARE(overrides::setProperty(o, "main", "fill.opacity", 0.8), QString());
        QCOMPARE(overrides::setProperty(o, "main", "fill.radius", 0.05), QString());
        QCOMPARE(overrides::setProperty(o, "main", "fill.padding", 0.03), QString());

        const QJsonObject valid = o;
        QVERIFY(!overrides::setProperty(o, "main", "italic", "yes").isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "capitalization", "loud").isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "letterSpacing", 1.5).isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "opacity", 1.5).isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "fill.radius", 0.5).isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "fill.padding", 0.5).isEmpty());
        QCOMPARE(o, valid);

        const RegionStyle styled = *effectiveStyle(builtInLyricsTemplate(), "main", o);
        QVERIFY(styled.italic && styled.underline && styled.strikeout);
        QCOMPARE(styled.capitalization, Capitalization::AllCaps);
        QCOMPARE(styled.hAlign, HAlign::Justify);
        QCOMPARE(styled.letterSpacing, 0.15);
        QCOMPARE(styled.opacity, 0.7);
        QVERIFY(styled.fill.enabled);
        QCOMPARE(styled.fill.color, QStringLiteral("#112233"));
        QCOMPARE(styled.fill.opacity, 0.8);
        QCOMPARE(styled.fill.radius, 0.05);
        QCOMPARE(styled.fill.padding, 0.03);

        overrides::resetAll(o);
        QCOMPARE(o, QJsonObject());
    }

    // A slide overrides its box's stroke and shadow one key at a time, as it does the fill (#400).
    void boxStrokeAndShadowOverrides()
    {
        QJsonObject o;
        QCOMPARE(overrides::setProperty(o, "main", "boxStroke.enabled", true), QString());
        QCOMPARE(overrides::setProperty(o, "main", "boxStroke.color", "#ff0000"), QString());
        QCOMPARE(overrides::setProperty(o, "main", "boxStroke.width", 0.01), QString());
        QCOMPARE(overrides::setProperty(o, "main", "boxShadow.enabled", true), QString());
        QCOMPARE(overrides::setProperty(o, "main", "boxShadow.blur", 0.4), QString());

        const QJsonObject valid = o;
        QVERIFY(!overrides::setProperty(o, "main", "boxStroke.width", 0.5).isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "boxStroke.color", "red").isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "boxShadow.offset", 1.0).isEmpty());
        QCOMPARE(o, valid);
        QCOMPARE(overrides::overriddenProperties(o, "main"),
                 (QStringList{"boxShadow.blur", "boxShadow.enabled", "boxStroke.color", "boxStroke.enabled",
                              "boxStroke.width"}));

        const RegionStyle styled = *effectiveStyle(builtInLyricsTemplate(), "main", o);
        QVERIFY(styled.boxStroke.enabled);
        QCOMPARE(styled.boxStroke.color, QStringLiteral("#ff0000"));
        QCOMPARE(styled.boxStroke.width, 0.01);
        QVERIFY(styled.boxShadow.enabled);
        QCOMPARE(styled.boxShadow.blur, 0.4);
        // The text's shadow follows the template.
        QCOMPARE(styled.shadow, builtInLyricsTemplate().region("main")->style.shadow);
    }

    // A slide can turn and mirror its box, and everything else follows the template (#401).
    void rotationAndFlipOverrides()
    {
        QJsonObject o;
        QCOMPARE(overrides::setProperty(o, "main", "rotation", -15), QString());
        RegionStyle expected = builtInLyricsTemplate().region("main")->style;
        expected.rotation = -15;
        QCOMPARE(*effectiveStyle(builtInLyricsTemplate(), "main", o), expected);

        QCOMPARE(overrides::setProperty(o, "main", "flipH", true), QString());
        QCOMPARE(overrides::setProperty(o, "main", "flipV", true), QString());
        const QJsonObject valid = o;
        QVERIFY(!overrides::setProperty(o, "main", "rotation", 181).isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "flipH", 1).isEmpty());
        QCOMPARE(o, valid);
        QCOMPARE(overrides::overriddenProperties(o, "main"), (QStringList{"flipH", "flipV", "rotation"}));
        expected.flipH = expected.flipV = true;
        QCOMPARE(*effectiveStyle(builtInLyricsTemplate(), "main", o), expected);
    }

    // A slide can put its fill behind the lines and let its text grow. Everything else still comes from the
    // template (#402).
    void lineFillAndGrowthOverrides()
    {
        Template t = builtInLyricsTemplate();
        t.region("main")->style.fill = {true, QStringLiteral("#223344"), 0.7, 0.01, 0.02};
        QJsonObject o;
        QCOMPARE(overrides::setProperty(o, "main", "fill.lines", true), QString());
        RegionStyle expected = t.region("main")->style;
        expected.fill.lines = true;
        QCOMPARE(*effectiveStyle(t, "main", o), expected);

        QCOMPARE(overrides::setProperty(o, "main", "growToFit", true), QString());
        const QJsonObject valid = o;
        QVERIFY(!overrides::setProperty(o, "main", "fill.lines", "yes").isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "growToFit", 1).isEmpty());
        QCOMPARE(o, valid);
        QCOMPARE(overrides::overriddenProperties(o, "main"), (QStringList{"fill.lines", "growToFit"}));
        expected.growToFit = true;
        QCOMPARE(*effectiveStyle(t, "main", o), expected);
    }

    // A slide can make its text a list, or turn off the list that its template sets (#600).
    void listOverrides()
    {
        Template t = builtInLyricsTemplate();
        QJsonObject o;
        QCOMPARE(overrides::setProperty(o, "main", "list", "number"), QString());
        const QJsonObject valid = o;
        QVERIFY(!overrides::setProperty(o, "main", "list", "letters").isEmpty());
        QCOMPARE(o, valid);
        QCOMPARE(overrides::overriddenProperties(o, "main"), QStringList{"list"});
        RegionStyle expected = t.region("main")->style;
        expected.list = TextList::Number;
        QCOMPARE(*effectiveStyle(t, "main", o), expected);

        t.region("main")->style.list = TextList::Bullet;
        QCOMPARE(overrides::setProperty(o, "main", "list", "none"), QString());
        QCOMPARE(effectiveStyle(t, "main", o)->list, TextList::None);
    }

    // A slide can scroll its text, change only the template's speed, or stop the template's scroll (#599).
    void scrollOverrides()
    {
        Template t = builtInLyricsTemplate();
        QJsonObject o;
        QCOMPARE(overrides::setProperty(o, "main", "scroll.direction", "left"), QString());
        const QJsonObject valid = o;
        QVERIFY(!overrides::setProperty(o, "main", "scroll.direction", "up").isEmpty());
        QVERIFY(!overrides::setProperty(o, "main", "scroll.speed", 0.6).isEmpty());
        QCOMPARE(o, valid);
        QCOMPARE(overrides::overriddenProperties(o, "main"), QStringList{"scroll.direction"});
        RegionStyle expected = t.region("main")->style;
        expected.scroll = {ScrollDirection::Left, 0.1};
        QCOMPARE(*effectiveStyle(t, "main", o), expected);

        t.region("main")->style.scroll = {ScrollDirection::Right, 0.3};
        QCOMPARE(effectiveStyle(t, "main", o)->scroll, (Scroll{ScrollDirection::Left, 0.3}));
        QCOMPARE(overrides::setProperty(o, "main", "scroll.direction", "none"), QString());
        QVERIFY(!effectiveStyle(t, "main", o)->scroll.enabled());
    }

    // A slide's Scaling choice is stored only where it differs from the template. A slide can turn off the
    // growth that its template sets, and turning it on again removes the override (#402).
    void aScalingChoiceOverridesOnlyWhatDiffers()
    {
        Template t = builtInLyricsTemplate();
        t.region("main")->style.growToFit = true;
        QJsonObject o{{"notes", "Softly"}};
        const QJsonObject clean = o;
        QCOMPARE(overrides::setTextScaling(o, "main", t, TextScaling::ShrinkToFit), QString());
        QCOMPARE(overrides::overriddenProperties(o, "main"), QStringList{"growToFit"});
        QVERIFY(!effectiveStyle(t, "main", o)->growToFit);
        QCOMPARE(overrides::setTextScaling(o, "main", t, TextScaling::Fixed), QString());
        QCOMPARE(textScaling(*effectiveStyle(t, "main", o)), TextScaling::Fixed);
        QCOMPARE(overrides::setTextScaling(o, "main", t, TextScaling::FillBox), QString());
        QCOMPARE(o, clean);
        QCOMPARE(overrides::setTextScaling(o, "reference", t, TextScaling::Fixed), QString());   // no such box
        QCOMPARE(o, clean);
    }

    // Resetting the Scaling of text that is smaller than the template's minSize gives the template's choice,
    // with a minSize that the text size allows (#402).
    void resettingTheScalingOfSmallTextGivesTheTemplatesChoice()
    {
        for (const TextScaling choice : {TextScaling::ShrinkToFit, TextScaling::Fixed, TextScaling::FillBox}) {
            Template t = builtInLyricsTemplate();
            RegionStyle &base = t.region("main")->style;
            base = withTextScaling(base, choice, base);
            for (const TextScaling own : {TextScaling::ShrinkToFit, TextScaling::Fixed, TextScaling::FillBox}) {
                QJsonObject o;
                QCOMPARE(overrides::setProperties(o, "main", {{"maxSize", 0.03}, {"minSize", 0.02}}), QString());
                QCOMPARE(overrides::setTextScaling(o, "main", t, own), QString());
                QCOMPARE(overrides::resetTextScaling(o, "main", t), QString());
                const RegionStyle after = *effectiveStyle(t, "main", o);
                QCOMPARE(textScaling(after), choice);
                QCOMPARE(after.maxSize, 0.03);
                QCOMPARE(after.minSize, choice == TextScaling::Fixed ? 0.03 : 0.025);
                QVERIFY(!overrides::overriddenProperties(o, "main").contains("growToFit"));
            }
        }
    }

    // Resetting the Scaling of text with a size of its own gives the template's choice, whatever the size (#402).
    void resettingTheScalingOfTextWithItsOwnSize_data()
    {
        QTest::addColumn<TextScaling>("choice");
        QTest::addColumn<double>("maxSize");
        QTest::addColumn<TextScaling>("own");
        QTest::addColumn<QStringList>("left");   // the overrides after the reset
        const double larger = 100 / 1080.0, justOverMin = 38 / 1080.0;   // the template's minSize is 37.8 px
        QTest::newRow("larger, fixed") << TextScaling::Fixed << larger << TextScaling::Fixed << QStringList{"maxSize", "minSize"};
        QTest::newRow("just over minSize") << TextScaling::ShrinkToFit << justOverMin << TextScaling::ShrinkToFit
                                           << QStringList{"maxSize", "minSize"};
        QTest::newRow("larger, shrinks") << TextScaling::ShrinkToFit << larger << TextScaling::Fixed << QStringList{"maxSize"};
    }

    void resettingTheScalingOfTextWithItsOwnSize()
    {
        QFETCH(TextScaling, choice);
        QFETCH(double, maxSize);
        QFETCH(TextScaling, own);
        QFETCH(QStringList, left);
        Template t = builtInLyricsTemplate();
        RegionStyle &base = t.region("main")->style;
        base.minSize = 0.035;
        base = withTextScaling(base, choice, base);
        QJsonObject o;
        QCOMPARE(overrides::setProperty(o, "main", "maxSize", maxSize), QString());
        QCOMPARE(overrides::setTextScaling(o, "main", t, own), QString());
        QCOMPARE(overrides::resetTextScaling(o, "main", t), QString());
        QCOMPARE(textScaling(*effectiveStyle(t, "main", o)), choice);
        QCOMPARE(effectiveStyle(t, "main", o)->maxSize, maxSize);
        QCOMPARE(overrides::overriddenProperties(o, "main"), left);
    }

    // Several properties are set together or not at all.
    void severalPropertiesAreSetTogether()
    {
        QJsonObject o;
        QCOMPARE(overrides::setProperties(o, "main", {{"frame.x", 0.2}, {"rotation", 45}}), QString());
        QCOMPARE(overrides::overriddenProperties(o, "main"), (QStringList{"frame.x", "rotation"}));
        const QJsonObject valid = o;
        QVERIFY(overrides::setProperties(o, "main", {{"frame.y", 0.3}, {"rotation", 200}}).contains("rotation"));
        QCOMPARE(o, valid);
        // Every placement property is a region property.
        for (const QString &path : overrides::placementProperties())
            QVERIFY2(overrides::regionProperties().contains(path), qPrintable(path));
    }

    // The operator's planned length for a service item (#562), in whole seconds.
    void aPlannedLengthIsSetReadAndReset()
    {
        QJsonObject o = parse("{'template': 'x', 'future': 1}");
        const QJsonObject original = o;
        QCOMPARE(overrides::ownPlannedSeconds(o), std::nullopt);
        overrides::setOwnPlannedSeconds(o, 300);
        QCOMPARE(o, parse("{'template': 'x', 'future': 1, 'plannedSeconds': 300}"));
        QCOMPARE(overrides::ownPlannedSeconds(o), 300);
        overrides::setOwnPlannedSeconds(o, std::nullopt);
        QCOMPARE(o, original);
    }

    void aPlannedLengthThatIsntValidReadsAsNone()
    {
        for (const char *bad : {"0", "-5", "86401", "1.5", "'300'", "null", "true"}) {
            const QJsonObject o = parse(qPrintable(QStringLiteral("{'plannedSeconds': %1}").arg(QLatin1String(bad))));
            QVERIFY2(o.contains("plannedSeconds"), bad);
            QVERIFY2(!overrides::ownPlannedSeconds(o), bad);
        }
        QCOMPARE(overrides::ownPlannedSeconds(parse("{'plannedSeconds': 1}")), 1);
        QCOMPARE(overrides::ownPlannedSeconds(parse("{'plannedSeconds': 86400}")), 86400);
    }

    // It isn't style, so "Reset all" keeps it.
    void resettingTheStyleKeepsThePlannedLength()
    {
        QJsonObject o = parse("{'plannedSeconds': 300, 'regions': {'main': {'color': '#ffcc00'}}}");
        overrides::resetAll(o);
        QCOMPARE(o, parse("{'plannedSeconds': 300}"));
    }

    // An item's slide timer (#377): how long each slide stays, and what follows the last slide.
    void aSlideTimerIsSetReadAndRemoved()
    {
        QJsonObject o = parse("{'template': 'x', 'future': 1}");
        const QJsonObject original = o;
        QCOMPARE(overrides::slideAdvance(o), std::nullopt);
        overrides::setSlideAdvance(o, SlideAdvance{10, SlideAdvance::Then::StartOver});
        QCOMPARE(o, parse("{'template': 'x', 'future': 1, 'advance': {'seconds': 10, 'then': 'startOver'}}"));
        QCOMPARE(overrides::slideAdvance(o), (SlideAdvance{10, SlideAdvance::Then::StartOver}));
        overrides::setSlideAdvance(o, SlideAdvance{20, SlideAdvance::Then::NextItem});
        QCOMPARE(o.value("advance").toObject(), parse("{'seconds': 20, 'then': 'nextItem'}"));
        overrides::setSlideAdvance(o, SlideAdvance{20, SlideAdvance::Then::Stay});
        QCOMPARE(o.value("advance").toObject(), parse("{'seconds': 20}"));
        QCOMPARE(overrides::slideAdvance(o), (SlideAdvance{20, SlideAdvance::Then::Stay}));
        overrides::setSlideAdvance(o, std::nullopt);
        QCOMPARE(o, original);
    }

    void aSlideTimerKeepsTheKeysItDoesntKnow()
    {
        QJsonObject o = parse("{'advance': {'seconds': 10, 'then': 'startOver', 'future': 1}}");
        overrides::setSlideAdvance(o, SlideAdvance{5, SlideAdvance::Then::Stay});
        QCOMPARE(o, parse("{'advance': {'seconds': 5, 'future': 1}}"));
    }

    void aSlideTimerThatIsntValidReadsAsNone()
    {
        for (const char *bad : {"0", "-5", "3601", "1.5", "'10'", "null", "true"}) {
            const QJsonObject o = parse(qPrintable(QStringLiteral("{'advance': {'seconds': %1}}").arg(QLatin1String(bad))));
            QVERIFY2(!overrides::slideAdvance(o), bad);
        }
        QVERIFY(!overrides::slideAdvance(parse("{'advance': 10}")));
        QVERIFY(!overrides::slideAdvance(parse("{'advance': {'then': 'startOver'}}")));
        QCOMPARE(overrides::slideAdvance(parse("{'advance': {'seconds': 1}}"))->seconds, 1);
        QCOMPARE(overrides::slideAdvance(parse("{'advance': {'seconds': 3600}}"))->seconds, 3600);
        // The value is from a newer version. Staying on the last slide is the safe choice.
        QCOMPARE(overrides::slideAdvance(parse("{'advance': {'seconds': 10, 'then': 'explode'}}")),
                 (SlideAdvance{10, SlideAdvance::Then::Stay}));
    }

    void resettingTheStyleKeepsTheSlideTimer()
    {
        QJsonObject o = parse("{'advance': {'seconds': 10}, 'regions': {'main': {'color': '#ffcc00'}}}");
        overrides::resetAll(o);
        QCOMPARE(o, parse("{'advance': {'seconds': 10}}"));
    }

    // One slide of an item with a slide timer can stay longer or shorter than the others (#602).
    void aSlidesOwnTimeIsSetReadAndRemoved()
    {
        QJsonObject o = parse("{'advance': {'seconds': 10, 'then': 'startOver'}}");
        const QJsonObject original = o;
        QCOMPARE(overrides::ownSlideSeconds(o, "a/0"), std::nullopt);
        overrides::setOwnSlideSeconds(o, "a/0", 20);
        overrides::setOwnSlideSeconds(o, "a/1", 5);
        QCOMPARE(o, parse("{'advance': {'seconds': 10, 'then': 'startOver', 'slides': {'a/0': 20, 'a/1': 5}}}"));
        QCOMPARE(overrides::ownSlideSeconds(o, "a/0"), 20);
        QCOMPARE(overrides::ownSlideSeconds(o, "a/1"), 5);
        QCOMPARE(overrides::ownSlideSeconds(o, "a/2"), std::nullopt);
        overrides::setOwnSlideSeconds(o, "a/0", std::nullopt);
        QCOMPARE(overrides::ownSlideSeconds(o, "a/0"), std::nullopt);
        overrides::setOwnSlideSeconds(o, "a/1", std::nullopt);
        QCOMPARE(o, original);   // stored as if no slide ever had one
    }

    void onlyAnItemWithASlideTimerHasOwnTimes()
    {
        QJsonObject o = parse("{'template': 'x'}");
        overrides::setOwnSlideSeconds(o, "a/0", 20);
        QCOMPARE(o, parse("{'template': 'x'}"));
        QCOMPARE(overrides::ownSlideSeconds(parse("{'advance': {'slides': {'a/0': 20}}}"), "a/0"), std::nullopt);

        // Changing the item's length keeps the slides' own times. Removing the timer removes them.
        o = parse("{'advance': {'seconds': 10, 'slides': {'a/0': 20}}}");
        overrides::setSlideAdvance(o, SlideAdvance{8, SlideAdvance::Then::NextItem});
        QCOMPARE(overrides::ownSlideSeconds(o, "a/0"), 20);
        overrides::setSlideAdvance(o, std::nullopt);
        overrides::setSlideAdvance(o, SlideAdvance{8, SlideAdvance::Then::NextItem});
        QCOMPARE(overrides::ownSlideSeconds(o, "a/0"), std::nullopt);
    }

    void aSlidesOwnTimeThatIsntValidReadsAsNone()
    {
        for (const char *bad : {"0", "-5", "3601", "5000", "1.5", "'20'", "null", "true", "{}"}) {
            const QJsonObject o = parse(qPrintable(
                QStringLiteral("{'advance': {'seconds': 10, 'slides': {'a/0': %1, 'a/1': 20}}}").arg(QLatin1String(bad))));
            QVERIFY2(!overrides::ownSlideSeconds(o, "a/0"), bad);
            QCOMPARE(overrides::ownSlideSeconds(o, "a/1"), 20);
        }
        QVERIFY(!overrides::ownSlideSeconds(parse("{'advance': {'seconds': 10, 'slides': 20}}"), "a/0"));
    }

    // The planned length and the slide timer change nothing on screen. They are copied as stored.
    void runSettingsAreTakenWithoutTheRest()
    {
        QJsonObject to = parse("{'template': 'x', 'plannedSeconds': 60}");
        overrides::takeRunSettings(to, parse("{'template': 'y', 'advance': {'seconds': 10, 'future': 1}}"));
        QCOMPARE(to, parse("{'template': 'x', 'advance': {'seconds': 10, 'future': 1}}"));
        overrides::takeRunSettings(to, parse("{'plannedSeconds': 300}"));
        QCOMPARE(to, parse("{'template': 'x', 'plannedSeconds': 300}"));
        overrides::takeRunSettings(to, parse("{'advance': {'seconds': 10, 'slides': {'a/0': 20}}}"));
        QCOMPARE(overrides::ownSlideSeconds(to, "a/0"), 20);
    }

    // A slide of an item can run a saved macro when it goes live (#604). It doesn't need a slide timer.
    void aSlidesMacroIsSetReadAndRemoved()
    {
        const QUuid id("{11111111-2222-3333-4444-555555555555}");
        QJsonObject o = parse("{'template': 'x', 'future': 1}");
        const QJsonObject original = o;
        QCOMPARE(overrides::slideMacro(o, "a/0"), std::nullopt);
        overrides::setSlideMacro(o, "a/0", overrides::SlideMacroRef{id, "Sermon Start"});
        overrides::setSlideMacro(o, "a/1", overrides::SlideMacroRef{id, "Sermon Start"});
        QCOMPARE(o.value("macros").toObject(),
                 parse("{'a/0': {'id': '11111111-2222-3333-4444-555555555555', 'name': 'Sermon Start'},"
                       " 'a/1': {'id': '11111111-2222-3333-4444-555555555555', 'name': 'Sermon Start'}}"));
        QCOMPARE(overrides::slideMacro(o, "a/0"), (overrides::SlideMacroRef{id, "Sermon Start"}));
        QCOMPARE(overrides::slideMacro(o, "a/2"), std::nullopt);
        overrides::setSlideMacro(o, "a/0", std::nullopt);
        QCOMPARE(overrides::slideMacro(o, "a/0"), std::nullopt);
        QVERIFY(overrides::slideMacro(o, "a/1"));
        overrides::setSlideMacro(o, "a/1", std::nullopt);
        QCOMPARE(o, original);   // stored as if no slide ever had one
    }

    void aDamagedSlideMacroReadsAsNoneAndIsKept()
    {
        const QUuid id = QUuid::createUuid();
        for (const char *bad : {"20", "'x'", "null", "[]", "{}", "{'name': 'Sermon'}", "{'id': 'nope', 'name': 'Sermon'}"}) {
            QJsonObject o = parse(qPrintable(QStringLiteral("{'macros': {'a/0': %1}}").arg(QLatin1String(bad))));
            const QJsonValue damaged = o.value("macros").toObject().value("a/0");
            QVERIFY2(!overrides::slideMacro(o, "a/0"), bad);
            overrides::setSlideMacro(o, "a/1", overrides::SlideMacroRef{id, "Sermon"});
            QCOMPARE(overrides::slideMacro(o, "a/1")->id, id);
            QCOMPARE(o.value("macros").toObject().value("a/0"), damaged);
        }
        QVERIFY(!overrides::slideMacro(parse("{'macros': 5}"), "a/0"));
    }

    void theSlidesMacrosAreARunSettingAndNotStyle()
    {
        const QJsonObject macros = parse("{'macros': {'a/0': {'id': '11111111-2222-3333-4444-555555555555', 'name': 'Sermon'}}}");
        QJsonObject o = macros;
        overrides::resetAll(o);
        QCOMPARE(o, macros);
        overrides::setSlideAdvance(o, std::nullopt);
        QCOMPARE(o, macros);

        QJsonObject to = parse("{'template': 'x'}");
        overrides::takeRunSettings(to, macros);
        QCOMPARE(to.value("macros"), macros.value("macros"));
        overrides::takeRunSettings(to, {});
        QCOMPARE(to, parse("{'template': 'x'}"));
    }

    // #180: Per-slide enabled & notes metadata live in slideOverrides without dirtying clean slides.
    void slideEnabledAndNotesMetadata()
    {
        QJsonObject o;
        QVERIFY(overrides::slideEnabled(o));
        QCOMPARE(overrides::slideNotes(o), QString());

        overrides::setSlideEnabled(o, false);
        QVERIFY(!overrides::slideEnabled(o));
        QCOMPARE(o.value("enabled").toBool(), false);
        QCOMPARE(overrides::propertyCount(o), 0);   // metadata isn't template style

        QCOMPARE(overrides::setSlideNotes(o, QStringLiteral("Cue acoustic guitar")), QString());
        QCOMPARE(overrides::slideNotes(o), QStringLiteral("Cue acoustic guitar"));
        QCOMPARE(overrides::propertyCount(o), 0);

        // Over-limit notes are refused without changing existing notes.
        QVERIFY(!overrides::setSlideNotes(o, QString(overrides::kMaxNotesLength + 1, 'a')).isEmpty());
        QCOMPARE(overrides::slideNotes(o), QStringLiteral("Cue acoustic guitar"));

        // Style reset keeps enabled, notes, background, and unknown keys intact.
        const QUuid bg = QUuid::createUuid();
        overrides::setBackground(o, BackgroundRef::media(bg));
        overrides::setProperty(o, "main", "color", "#ffcc00");
        overrides::resetAll(o);
        QVERIFY(!overrides::slideEnabled(o));
        QCOMPARE(overrides::slideNotes(o), QStringLiteral("Cue acoustic guitar"));
        QCOMPARE(overrideBackground(o).mediaAsset(), bg);
        QVERIFY(!o.contains("regions"));

        // Restoring defaults omits the keys so clean slides stay {}.
        overrides::setSlideEnabled(o, true);
        QCOMPARE(overrides::setSlideNotes(o, QString()), QString());
        overrides::setBackground(o, BackgroundRef());
        QCOMPARE(o, QJsonObject());

        // Malformed stored metadata fails soft.
        QVERIFY(overrides::slideEnabled(parse("{'enabled': 'false'}")));
        QCOMPARE(overrides::slideNotes(parse("{'notes': 42}")), QString());
    }

    // A slide's label (#405) is content, so a style reset keeps it.
    void slideLabelMetadata()
    {
        const overrides::SlideLabelRef label{QUuid::createUuid(), QStringLiteral("Instrumental")};
        QJsonObject o = parse("{'future': 1}");
        QCOMPARE(overrides::slideLabel(o), std::nullopt);
        QCOMPARE(overrides::setSlideLabel(o, label), QString());
        QCOMPARE(overrides::slideLabel(o), std::optional(label));
        QCOMPARE(o.value("label").toObject(),
                 (QJsonObject{{"id", label.id.toString(QUuid::WithoutBraces)}, {"name", "Instrumental"}}));
        QCOMPARE(overrides::propertyCount(o), 0);
        overrides::setProperty(o, "main", "color", "#ffcc00");
        overrides::resetAll(o);
        QCOMPARE(overrides::slideLabel(o), std::optional(label));

        // The name is stored trimmed.
        QCOMPARE(overrides::setSlideLabel(o, overrides::SlideLabelRef{label.id, " Instrumental "}), QString());
        QCOMPARE(o["label"].toObject()["name"].toString(), label.name);

        // A refused label changes nothing.
        const QJsonObject before = o;
        QVERIFY(!overrides::setSlideLabel(o, overrides::SlideLabelRef{QUuid(), "Repeat"}).isEmpty());
        QVERIFY(!overrides::setSlideLabel(o, overrides::SlideLabelRef{label.id, "  "}).isEmpty());
        const QString tooLong(overrides::kMaxSlideLabelNameLength + 1, 'a');
        QVERIFY(!overrides::setSlideLabel(o, overrides::SlideLabelRef{label.id, tooLong}).isEmpty());
        QCOMPARE(o, before);

        QCOMPARE(overrides::setSlideLabel(o, std::nullopt), QString());
        QCOMPARE(o, parse("{'future': 1}"));

        // Malformed stored labels don't cause an error.
        QCOMPARE(overrides::slideLabel(parse("{'label': 'Repeat'}")), std::nullopt);
        QCOMPARE(overrides::slideLabel(parse("{'label': {'name': 'Repeat'}}")), std::nullopt);
        o = {{"label", QJsonObject{{"id", label.id.toString()}, {"name", 42}}}};
        QCOMPARE(overrides::slideLabel(o), std::nullopt);
        o = {{"label", QJsonObject{{"id", label.id.toString()}, {"name", tooLong}}}};
        QCOMPARE(overrides::slideLabel(o)->name.size(), overrides::kMaxSlideLabelNameLength);
    }

    // #504: a slide's own text for an added box.
    void aSlidesRegionTextIsSetReadAndReset()
    {
        QJsonObject o;
        QCOMPARE(overrides::regionText(o, "label"), std::nullopt);

        QCOMPARE(overrides::setRegionText(o, "label", "Communion\nTake and eat"), QString());
        QCOMPARE(overrides::regionText(o, "label"), QStringLiteral("Communion\nTake and eat"));
        QCOMPARE(o, parse("{'regions': {'label': {'text': 'Communion\\nTake and eat'}}}"));
        QCOMPARE(overrides::propertyCount(o), 0);   // text isn't style
        QVERIFY(overrides::overriddenProperties(o, "label").isEmpty());

        // Empty text also counts as the slide's own, and makes a blank box on this slide.
        QCOMPARE(overrides::setRegionText(o, "label", ""), QString());
        QCOMPARE(overrides::regionText(o, "label"), QString(""));

        // Reset removes the text and the objects it leaves empty, and keeps the region's style.
        overrides::setProperty(o, "label", "color", "#ffcc00");
        overrides::resetRegionText(o, "label");
        QCOMPARE(overrides::regionText(o, "label"), std::nullopt);
        QCOMPARE(o, parse("{'regions': {'label': {'color': '#ffcc00'}}}"));
        overrides::resetProperty(o, "label", "color");
        QCOMPARE(o, QJsonObject());
    }

    void aBadRegionTextIsRefusedAndNothingChanges()
    {
        QJsonObject o;
        overrides::setRegionText(o, "label", "Before");
        QVERIFY(!overrides::setRegionText(o, "label", QString(overrides::kMaxRegionTextLength + 1, 'a')).isEmpty());
        QVERIFY(!overrides::setRegionText(o, " ", "x").isEmpty());
        QCOMPARE(o, parse("{'regions': {'label': {'text': 'Before'}}}"));
        QCOMPARE(overrides::setRegionText(o, "label", QString(overrides::kMaxRegionTextLength, 'a')), QString());

        // A stored value that isn't text reads as none, and one that's too long reads cut to the limit.
        QCOMPARE(overrides::regionText(parse("{'regions': {'label': {'text': 42}}}"), "label"), std::nullopt);
        QJsonObject tooLong;
        tooLong["regions"] = QJsonObject{{"label", QJsonObject{{"text", QString(overrides::kMaxRegionTextLength + 5, 'b')}}}};
        QCOMPARE(overrides::regionText(tooLong, "label")->size(), overrides::kMaxRegionTextLength);
    }

    void resettingTheStyleKeepsTheSlidesRegionText()
    {
        QJsonObject o;
        overrides::setRegionText(o, "label", "Offering");
        overrides::setProperty(o, "label", "color", "#ffcc00");
        overrides::setProperty(o, "main", "color", "#ffcc00");
        overrides::resetAll(o);
        QCOMPARE(o, parse("{'regions': {'label': {'text': 'Offering'}}}"));
    }

    void regionTextsListsASlidesTextByRegion()
    {
        QJsonObject o;
        QVERIFY(overrides::regionTexts(o).isEmpty());
        overrides::setRegionText(o, "b", "B");
        overrides::setRegionText(o, "a", "");
        overrides::setProperty(o, "main", "color", "#ffcc00");
        QCOMPARE(overrides::regionTexts(o), (QMap<QString, QString>{{"a", ""}, {"b", "B"}}));
        QVERIFY(overrides::regionTexts(parse("{'regions': {'label': {'text': 42}}}")).isEmpty());
    }
};

QTEST_MAIN(OverridesTest)
#include "tst_overrides.moc"

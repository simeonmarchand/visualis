#include "library/library.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "song/songtext.h"
#include "template/boxgeometry.h"
#include "template/overrides.h"
#include "template/template.h"
#include "template/templatejson.h"
#include "template/templatestore.h"

#include <QJsonArray>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtMath>
#include <QtTest>

#include "otherprogram.h"

using namespace visualis;

namespace {

QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

QJsonObject object(const QByteArray &bytes) { return QJsonDocument::fromJson(bytes).object(); }

// A template with every property away from its default, so a round trip shows each one.
Template sample()
{
    Template t;
    t.name = QStringLiteral("Lower third");
    t.kind = TemplateKind::LowerThird;
    t.safeAreaX = 0.05;
    t.safeAreaY = 0.1;
    t.transitions.content = {TransitionKind::Fade, 450};
    t.transitions.background = {TransitionKind::Cut, 0};
    RegionStyle a;
    a.frame = QRectF(0.1, 0.7, 0.8, 0.2);
    a.fontFamily = QStringLiteral("Avenir Next");
    a.maxSize = 0.06;
    a.minSize = 0.02;
    a.growToFit = true;
    a.weight = 700;
    a.italic = true;
    a.underline = true;
    a.strikeout = true;
    a.capitalization = Capitalization::AllCaps;
    a.list = TextList::Number;
    a.scroll = {ScrollDirection::Left, 0.25};
    a.letterSpacing = 0.12;
    a.opacity = 0.85;
    a.color = QStringLiteral("#80ffcc00");
    a.hAlign = HAlign::Justify;
    a.vAlign = VAlign::Bottom;
    a.lineHeight = 1.25;
    a.shadow = {true, QStringLiteral("#102030"), 0.4, 0.2, -0.01};
    a.outline = {QStringLiteral("#ffffff"), 0.002};
    a.fill = {true, QStringLiteral("#112233"), 0.75, 0.04, 0.02, true};
    a.boxStroke = {true, QStringLiteral("#80ff0000"), 0.004};
    a.boxShadow = {true, QStringLiteral("#203040"), 0.5, 0.3, 0.01};
    a.rotation = -12.5;
    a.flipH = true;
    a.flipV = true;
    RegionStyle b;
    b.frame = QRectF(0.1, 0.9, 0.5, 0.05);
    b.capitalization = Capitalization::TitleCase;
    b.list = TextList::Bullet;
    b.scroll = {ScrollDirection::Right, 0.02};
    b.hAlign = HAlign::Right;
    b.vAlign = VAlign::Top;
    t.regions << TextRegion{"title", "Title", a, {}} << TextRegion{"subtitle", "Subtitle", b, {}};
    return t;
}

// Everything but what's kept for unknown keys.
void compareTemplates(Template a, Template b)
{
    a.extra = b.extra = {};
    for (TextRegion &r : a.regions) r.extra = {};
    for (TextRegion &r : b.regions) r.extra = {};
    QCOMPARE(a, b);
}

QByteArray minimal(const QJsonObject &more = {})
{
    QJsonObject o{{"format", "visualis-template"}, {"version", 1}, {"name", "T"}};
    for (auto it = more.begin(); it != more.end(); ++it)
        o[it.key()] = *it;
    return json(o);
}

} // namespace

class TemplateTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir.emplace();
        auto r = Library::open(m_dir->path());
        QVERIFY2(r.library, qPrintable(r.message));
        m_library = std::move(r.library);
    }
    void cleanup()
    {
        m_library.reset();
        m_dir.reset();
    }

    // Changing a box through region() changes only that copy of the template. A copy that shares
    // its regions, such as the library's snapshot or an editor's undo history, stays the same (#404).
    void changingARegionLeavesOtherCopiesAlone()
    {
        const Template original = builtInLyricsTemplate();
        Template copy = original;
        copy.region(QStringLiteral("main"))->style.color = QStringLiteral("#ffcc00");
        QCOMPARE(copy.region(QStringLiteral("main"))->style.color, QStringLiteral("#ffcc00"));
        QCOMPARE(original.region(QStringLiteral("main"))->style.color, builtInLyricsTemplate().region(QStringLiteral("main"))->style.color);
        QVERIFY(original != copy);
    }

    // Simeon's rule (plan 5.4): cuts by default, on both layers; fades are an option.
    void bothLayersCutByDefault()
    {
        for (const Transitions &t : {Transitions(), builtInLyricsTemplate().transitions, Template().transitions}) {
            QCOMPARE(t.content.kind, TransitionKind::Cut);
            QCOMPARE(t.background.kind, TransitionKind::Cut);
        }
        // A template file without transitions reads as cuts too.
        const QByteArray json = R"({"format": "visualis-template", "version": 1, "name": "Bare", "kind": "lyrics",
                                    "regions": [{"id": "main", "name": "Lyrics"}]})";
        const TemplateJsonResult r = templateFromJson(json);
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.tmpl->transitions.background.kind, TransitionKind::Cut);
    }

    // #414: dip and push round-trip through a template file on either layer, under the names the
    // file and QML use.
    void everyTransitionKindRoundTrips_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("cut") << "cut" << TransitionKind::Cut;
        QTest::newRow("fade") << "fade" << TransitionKind::Fade;
        QTest::newRow("dip") << "dip" << TransitionKind::Dip;
        QTest::newRow("push") << "push" << TransitionKind::Push;
    }

    void everyTransitionKindRoundTrips()
    {
        QFETCH(QString, name);
        QFETCH(TransitionKind, kind);
        Template t = sample();
        t.transitions.content = {kind, 450};
        t.transitions.background = {kind, 700};
        QCOMPARE(t.transitions.content.kindName(), name);
        const QByteArray json = templateToJson(t);
        QCOMPARE(QJsonDocument::fromJson(json)["transitions"]["content"]["kind"].toString(), name);
        const TemplateJsonResult r = templateFromJson(json);
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QVERIFY(r.warnings.isEmpty());
        QCOMPARE(r.tmpl->transitions, t.transitions);
        QCOMPARE(transitionKindFromName(name), std::optional(kind));
    }

    // #414: what each kind draws partway through a change, the same on every renderer. Checks the
    // opacity and offset, in output widths, of the incoming and outgoing pictures.
    void eachKindMixesTheTwoPictures_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::addColumn<double>("progress");
        QTest::addColumn<bool>("covers");
        QTest::addColumn<TransitionMix>("mix");
        const TransitionMix done{1, 0, 0, 0};
        QTest::newRow("cut") << TransitionKind::Cut << 0.3 << false << done;
        QTest::newRow("fade starts") << TransitionKind::Fade << 0.0 << false << TransitionMix{0, 1, 0, 0};
        QTest::newRow("fade crossfades") << TransitionKind::Fade << 0.25 << false << TransitionMix{0.25, 0.75, 0, 0};
        QTest::newRow("fade over a cover") << TransitionKind::Fade << 0.25 << true << TransitionMix{0.25, 1, 0, 0};
        QTest::newRow("dip, first half") << TransitionKind::Dip << 0.25 << false << TransitionMix{0, 0.5, 0, 0};
        QTest::newRow("dip, halfway") << TransitionKind::Dip << 0.5 << true << TransitionMix{0, 0, 0, 0};
        QTest::newRow("dip, second half") << TransitionKind::Dip << 0.75 << false << TransitionMix{0.5, 0, 0, 0};
        QTest::newRow("push starts") << TransitionKind::Push << 0.0 << false << TransitionMix{1, 1, 1, 0};
        QTest::newRow("push") << TransitionKind::Push << 0.25 << true << TransitionMix{1, 1, 0.75, -0.25};
        for (TransitionKind k : {TransitionKind::Fade, TransitionKind::Dip, TransitionKind::Push})
            QTest::addRow("%s ends in place", qPrintable(transitionKindName(k))) << k << 1.0 << true << done;
    }

    void eachKindMixesTheTwoPictures()
    {
        QFETCH(TransitionKind, kind);
        QFETCH(double, progress);
        QFETCH(bool, covers);
        QFETCH(TransitionMix, mix);
        QCOMPARE(transitionMix(kind, progress, covers), mix);
        QCOMPARE(Transition({kind, 500}).mix(progress, covers), mix);
    }

    // #414: the one label every view gives a transition.
    void aTransitionIsNamedForTheOperator_data()
    {
        QTest::addColumn<Transition>("transition");
        QTest::addColumn<QString>("text");
        QTest::newRow("cut") << Transition{TransitionKind::Cut, 300} << "Cut";
        QTest::newRow("fade") << Transition{TransitionKind::Fade, 450} << "Fade · 450 ms";
        QTest::newRow("dip") << Transition{TransitionKind::Dip, 800} << "Dip · 800 ms";
        QTest::newRow("push") << Transition{TransitionKind::Push, 0} << "Push · 0 ms";
    }

    void aTransitionIsNamedForTheOperator()
    {
        QFETCH(Transition, transition);
        QFETCH(QString, text);
        QCOMPARE(transitionText(transition), text);
    }

    // #414: a layer by the name the template JSON and QML give it.
    void transitionsFindALayerByName()
    {
        Transitions t;
        QCOMPARE(t.layer(QStringLiteral("content")), &t.content);
        QCOMPARE(t.layer(QStringLiteral("background")), &t.background);
        QCOMPARE(t.layer(QStringLiteral("props")), nullptr);
        QCOMPARE(std::as_const(t).layer(QStringLiteral("content")), &t.content);
    }

    void anUnknownTransitionKindNameIsNone()
    {
        QCOMPARE(transitionKindFromName(QStringLiteral("wipe")), std::nullopt);
        QCOMPARE(transitionKindFromName(QString()), std::nullopt);
    }

    void jsonRoundTrips()
    {
        Template t = sample();
        t.id = QUuid::createUuid();
        t.revision = 7;
        t.created = QDateTime(QDate(2026, 11, 1), QTime(9, 30), QTimeZone::UTC);
        t.updated = QDateTime(QDate(2026, 11, 2), QTime(10, 0), QTimeZone::UTC);
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QVERIFY2(r.warnings.isEmpty(), qPrintable(r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
        QCOMPARE(templateToJson(*r.tmpl), templateToJson(t));

        const TemplateJsonResult builtIn = templateFromJson(templateToJson(builtInLyricsTemplate()));
        QVERIFY(builtIn.tmpl && builtIn.warnings.isEmpty());
        compareTemplates(*builtIn.tmpl, builtInLyricsTemplate());
    }

    void unknownKeysAreKept()
    {
        QJsonObject o = object(templateToJson(sample()));
        o["futureKey"] = "kept";
        QJsonObject transitions = o["transitions"].toObject();
        QJsonObject content = transitions["content"].toObject();
        content["easing"] = "outCubic";
        transitions["content"] = content;
        o["transitions"] = transitions;
        QJsonArray regions = o["regions"].toArray();
        QJsonObject region = regions[0].toObject();
        region["glow"] = QJsonObject{{"radius", 3}};
        QJsonObject shadow = region["shadow"].toObject();
        shadow["spread"] = 2;
        region["shadow"] = shadow;
        regions[0] = region;
        o["regions"] = regions;

        TemplateJsonResult r = templateFromJson(json(o));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        r.tmpl->regions[0].style.color = "#000000";   // an edit, then a save
        const QJsonObject out = object(templateToJson(*r.tmpl));
        QCOMPARE(out["futureKey"].toString(), QStringLiteral("kept"));
        QCOMPARE(out["transitions"]["content"]["easing"].toString(), QStringLiteral("outCubic"));
        const QJsonObject outRegion = out["regions"][0].toObject();
        QCOMPARE(outRegion["glow"]["radius"].toInt(), 3);
        QCOMPARE(outRegion["shadow"]["spread"].toInt(), 2);
        QCOMPARE(outRegion["shadow"]["opacity"].toDouble(), 0.4);
        QCOMPARE(outRegion["color"].toString(), QStringLiteral("#000000"));   // the edit wins
    }

    // #140: what each region of a stage template shows.
    void everyRegionSourceRoundTrips()
    {
        const QList<std::pair<RegionSource, QString>> sources = {
            {RegionSource::CurrentSlide, "current_slide"}, {RegionSource::NextSlide, "next_slide"},
            {RegionSource::ItemTitle, "item_title"},       {RegionSource::GroupName, "group_name"},
            {RegionSource::Clock, "clock"},                {RegionSource::Notes, "notes"},
            {RegionSource::Message, "message"},            {RegionSource::Timer, "timer"},
            {RegionSource::NextSlideNotes, "next_slide_notes"},
            {RegionSource::NextSlideGroup, "next_slide_group"},
            {RegionSource::NextArrangementGroup, "next_arrangement_group"},
            {RegionSource::CurrentSlideImage, "current_slide_image"},
            {RegionSource::NextSlideImage, "next_slide_image"},
            {RegionSource::AudienceOutput, "audience_output"},
            {RegionSource::FixedText, "fixed_text"},
            {RegionSource::VideoTimeLeft, "video_time_left"},
            {RegionSource::ItemTime, "item_time"},
        };
        Template t;
        t.name = "Stage";
        t.kind = TemplateKind::Stage;
        for (const auto &[source, name] : sources) {
            TextRegion r{name, name, RegionStyle{}, {}};
            r.source = source;
            t.regions << r;
        }
        const QJsonArray regions = object(templateToJson(t))["regions"].toArray();
        for (qsizetype i = 0; i < sources.size(); ++i)
            QCOMPARE(regions[i]["source"].toString(), sources[i].second);
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
    }

    // How the stage draws each source (#391). Group names draw on pills. Slide text, notes and fixed
    // text (#395) wrap, and the rest stay on one line.
    void eachSourceHasALook()
    {
        for (RegionSource pill : {RegionSource::GroupName, RegionSource::NextSlideGroup, RegionSource::NextArrangementGroup})
            QCOMPARE(regionSourceLook(pill), SourceLook::Pill);
        for (RegionSource wrapped : {RegionSource::CurrentSlide, RegionSource::NextSlide, RegionSource::Notes,
                                     RegionSource::NextSlideNotes, RegionSource::Message, RegionSource::FixedText})
            QCOMPARE(regionSourceLook(wrapped), SourceLook::Wrapped);
        // A picture box (#392) shows a line of text when it has no picture: "(end of service)".
        for (RegionSource line : {RegionSource::ItemTitle, RegionSource::Clock, RegionSource::CurrentSlideImage,
                                  RegionSource::NextSlideImage, RegionSource::AudienceOutput, RegionSource::Unknown})
            QCOMPARE(regionSourceLook(line), SourceLook::Line);
    }

    // The boxes that show the live slide keep its text when the audience's text is cleared. The text
    // is dimmed so singers don't lose their place (#392). The audience mirror hides the text, as the
    // audience output does.
    void onlyTheCurrentSlideDimsWhenCleared()
    {
        for (int i = 0; i <= int(RegionSource::Unknown); ++i) {
            const auto source = RegionSource(i);
            const bool dims = source == RegionSource::CurrentSlide || source == RegionSource::CurrentSlideImage;
            QVERIFY2(regionSourceDimsWhenCleared(source) == dims, qPrintable(regionSourceName(source)));
        }
    }

    // What each clock option draws (#394). A 12-hour clock shows midnight and noon as 12.
    void theClockFormatsTheTime_data()
    {
        QTest::addColumn<QTime>("time");
        QTest::addColumn<bool>("twelveHour");
        QTest::addColumn<bool>("amPm");
        QTest::addColumn<bool>("seconds");
        QTest::addColumn<QString>("expected");
        QTest::newRow("24-hour") << QTime(13, 5, 9) << false << true << true << "13:05:09";
        QTest::newRow("24-hour, no leading zero") << QTime(9, 5, 9) << false << true << true << "9:05:09";
        QTest::newRow("24-hour without seconds") << QTime(13, 5, 9) << false << true << false << "13:05";
        QTest::newRow("24-hour midnight") << QTime(0, 0, 0) << false << true << true << "0:00:00";
        QTest::newRow("24-hour noon") << QTime(12, 0, 0) << false << true << true << "12:00:00";
        QTest::newRow("24-hour has no AM/PM either way") << QTime(13, 5, 9) << false << false << true << "13:05:09";
        QTest::newRow("12-hour afternoon") << QTime(13, 5, 9) << true << true << true << "1:05:09 PM";
        QTest::newRow("12-hour morning without seconds") << QTime(9, 5, 9) << true << true << false << "9:05 AM";
        QTest::newRow("12-hour midnight") << QTime(0, 0, 0) << true << true << false << "12:00 AM";
        QTest::newRow("12-hour noon") << QTime(12, 0, 0) << true << true << false << "12:00 PM";
        QTest::newRow("12-hour after noon") << QTime(12, 30, 15) << true << true << true << "12:30:15 PM";
        QTest::newRow("12-hour before midnight") << QTime(23, 59, 59) << true << true << true << "11:59:59 PM";
        QTest::newRow("12-hour without AM/PM") << QTime(13, 5, 9) << true << false << true << "1:05:09";
        QTest::newRow("12-hour midnight without AM/PM") << QTime(0, 0, 0) << true << false << false << "12:00";
    }
    void theClockFormatsTheTime()
    {
        QFETCH(QTime, time);
        QFETCH(bool, twelveHour);
        QFETCH(bool, amPm);
        QFETCH(bool, seconds);
        QFETCH(QString, expected);
        const QLocale en(QLocale::English, QLocale::UnitedStates);
        QCOMPARE(formatClock(time, ClockFormat{twelveHour, amPm, seconds}, en), expected);
    }

    // Before #394 the stage drew Qt.formatTime(now, "h:mm:ss"), which is 24-hour because the format
    // has no AP. A template with no clock format still draws that.
    void theDefaultClockIsTheOldLook()
    {
        const QLocale en(QLocale::English, QLocale::UnitedStates);
        for (const QTime time : {QTime(0, 0, 0), QTime(9, 5, 9), QTime(12, 0, 0), QTime(23, 59, 59)})
            QCOMPARE(formatClock(time, ClockFormat{}, en), time.toString(u"h:mm:ss"));
        QCOMPARE(formatClock(QTime(), ClockFormat{}, en), QString());
    }

    // The AM/PM text is the locale's. It goes before the time in locales that put it there.
    void theAmPmTextAndPlaceFollowTheLocale()
    {
        const ClockFormat twelve{true, true, false};
        const QLocale ko(QLocale::Korean, QLocale::SouthKorea);
        QVERIFY(ko.pmText() != QStringLiteral("PM"));
        QCOMPARE(formatClock(QTime(13, 5), twelve, ko), ko.pmText() + QStringLiteral(" 1:05"));
        const QLocale es(QLocale::Spanish, QLocale::Spain);
        QCOMPARE(formatClock(QTime(9, 5), twelve, es), QStringLiteral("9:05 ") + es.amText());
    }

    // The digits stay ASCII, as Qt.formatTime drew them before #394, even in a locale with its own
    // digits.
    void theClockKeepsAsciiDigitsInEveryLocale()
    {
        const QLocale ar(QLocale::Arabic, QLocale::Egypt);
        QVERIFY(ar.toString(13) != QStringLiteral("13"));
        QCOMPARE(formatClock(QTime(13, 5, 9), ClockFormat{}, ar), QStringLiteral("13:05:09"));
        const QString twelve = formatClock(QTime(13, 5), ClockFormat{true, true, false}, ar);
        QVERIFY2(twelve.contains(QStringLiteral("1:05")) && twelve.contains(ar.pmText()), qPrintable(twelve));
    }

    void theClockFormatRoundTrips()
    {
        Template t;
        t.name = "Stage";
        t.kind = TemplateKind::Stage;
        t.regions << TextRegion{"clock", "Clock", {}, {}, RegionSource::Clock, ClockFormat{true, false, false}};
        const QJsonObject region = object(templateToJson(t))["regions"].toArray()[0].toObject();
        QCOMPARE(region["clock"].toObject(), (QJsonObject{{"twelveHour", true}, {"amPm", false}, {"seconds", false}}));
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
    }

    // Old templates have no "clock" key. They read with no warning and keep the old look. A box
    // that isn't a clock saves without the key.
    void aTemplateWithoutAClockFormatKeepsTheOldClock()
    {
        const QJsonArray regions{QJsonObject{{"id", "clock"}, {"source", "clock"}}};
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->regions[0].clock, ClockFormat{});
        QCOMPARE(builtInStageTemplate().region("clock")->clock, ClockFormat{});

        const QJsonObject lyrics = object(templateToJson(builtInLyricsTemplate()))["regions"].toArray()[0].toObject();
        QVERIFY(!lyrics.contains("clock"));
    }

    void aBadClockFormatIsReported_data()
    {
        QTest::addColumn<QJsonValue>("clock");
        QTest::newRow("not an object") << QJsonValue("12h");
        QTest::newRow("12-hour not a bool") << QJsonValue(QJsonObject{{"twelveHour", 12}});
        QTest::newRow("AM/PM not a bool") << QJsonValue(QJsonObject{{"amPm", "yes"}});
        QTest::newRow("seconds not a bool") << QJsonValue(QJsonObject{{"seconds", 0}});
    }
    void aBadClockFormatIsReported()
    {
        QFETCH(QJsonValue, clock);
        const QJsonArray regions{QJsonObject{{"id", "clock"}, {"source", "clock"}, {"clock", clock}}};
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("region \"clock\".clock"), qPrintable(r.warnings[0]));
        QCOMPARE(r.tmpl->regions[0].clock, ClockFormat{});
    }

    // Saving writes back a format read from a file even after it returns to the default, so the file
    // doesn't keep the old format. Saving also keeps keys this version doesn't read.
    void anEditedClockFormatReplacesTheOneRead()
    {
        const QJsonArray regions{QJsonObject{{"id", "notes"}, {"source", "notes"},
                                             {"clock", QJsonObject{{"twelveHour", true}, {"style", "digital"}}}}};
        TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QVERIFY(r.tmpl->regions[0].clock.twelveHour);
        r.tmpl->regions[0].clock = ClockFormat{};
        const QJsonObject out = object(templateToJson(*r.tmpl))["regions"].toArray()[0].toObject()["clock"].toObject();
        QCOMPARE(out["twelveHour"].toBool(), false);
        QCOMPARE(out["style"].toString(), QStringLiteral("digital"));
    }

    // A new box starts in the middle of the output, named for its source, in the style of
    // Default's box for that source. A box on a pill starts like Default's group box, and a
    // fixed-text box starts like Default's title, with text so it shows on the canvas (#395).
    void aNewStageBoxStartsLikeDefaults()
    {
        const Template stage = builtInStageTemplate();
        const TextRegion clock = newStageRegion(RegionSource::Clock);
        QCOMPARE(clock.source, RegionSource::Clock);
        QCOMPARE(clock.id, QStringLiteral("clock"));
        QCOMPARE(clock.name, QStringLiteral("Clock"));
        QCOMPARE(clock.style.fontFamily, stage.region("clock")->style.fontFamily);
        QCOMPARE(clock.style.frame, QRectF(0.3, 0.4, 0.4, 0.2));
        QVERIFY(clock.text.isEmpty());

        const TextRegion after = newStageRegion(RegionSource::NextArrangementGroup);
        QCOMPARE(after.style.weight, stage.region("group")->style.weight);
        QCOMPARE(after.style.frame, QRectF(0.3, 0.4, 0.4, 0.2));

        // A video's time left reads like a timer (#563), but Default has no box for it.
        const TextRegion left = newStageRegion(RegionSource::VideoTimeLeft);
        QCOMPARE(left.name, QStringLiteral("Video time left"));
        QCOMPARE(left.style.color, stage.region("timer")->style.color);
        QCOMPARE(left.style.fontFamily, stage.region("timer")->style.fontFamily);
        for (const TextRegion &r : stage.regions)
            QVERIFY(r.source != RegionSource::VideoTimeLeft);

        // So does a service item's time (#562).
        const TextRegion itemTime = newStageRegion(RegionSource::ItemTime);
        QCOMPARE(itemTime.name, QStringLiteral("Item time"));
        QCOMPARE(itemTime.style.color, stage.region("timer")->style.color);
        QCOMPARE(itemTime.style.fontFamily, stage.region("timer")->style.fontFamily);
        for (const TextRegion &r : stage.regions)
            QVERIFY(r.source != RegionSource::ItemTime);

        const TextRegion label = newStageRegion(RegionSource::FixedText);
        QCOMPARE(label.id, QStringLiteral("fixed_text"));
        QCOMPARE(label.name, QStringLiteral("Fixed text"));
        QCOMPARE(label.style.color, stage.region("title")->style.color);
        QCOMPARE(label.text, QStringLiteral("Text"));

        // A source that Default has no box for starts in the plain style.
        QCOMPARE(newStageRegion(RegionSource::Notes).style.color, RegionStyle{}.color);
    }

    // A text box added to a lyrics, scripture or title template shows fixed text (#397). It
    // starts mid-screen in a smaller version of the main region's look, with text so it's visible.
    void aNewTextBoxStartsInTheMainRegionsLook()
    {
        Template t = builtInLyricsTemplate();
        t.regions[0].style.fontFamily = QStringLiteral("Georgia");
        t.regions[0].style.color = QStringLiteral("#ffcc00");
        const TextRegion box = newRegion(t, RegionSource::FixedText);
        QCOMPARE(box.id, QStringLiteral("text"));
        QCOMPARE(box.name, QStringLiteral("Text"));
        QCOMPARE(box.source, RegionSource::FixedText);
        QCOMPARE(box.text, QStringLiteral("Text"));
        QCOMPARE(box.style.fontFamily, QStringLiteral("Georgia"));
        QCOMPARE(box.style.color, QStringLiteral("#ffcc00"));
        QCOMPARE(box.style.shadow, t.regions[0].style.shadow);
        QCOMPARE(box.style.frame, QRectF(0.3, 0.4, 0.4, 0.2));
        QCOMPARE(box.style.maxSize, 0.05);
        QVERIFY(box.style.minSize <= box.style.maxSize);

        // It keeps that size when the main region's text grows (#402).
        t.regions[0].style.growToFit = true;
        QVERIFY(!newRegion(t, RegionSource::FixedText).style.growToFit);
        t.regions[0].style.growToFit = false;

        // It starts with no list (#600).
        t.regions[0].style.list = TextList::Number;
        QCOMPARE(newRegion(t, RegionSource::FixedText).style.list, TextList::None);
        t.regions[0].style.list = TextList::None;

        // Its text doesn't scroll (#599).
        t.regions[0].style.scroll = {ScrollDirection::Left, 0.3};
        QCOMPARE(newRegion(t, RegionSource::FixedText).style.scroll, Scroll{});
        t.regions[0].style.scroll = {};

        // A template with no main region gives the plain style.
        Template bare = t;
        bare.regions.clear();
        QCOMPARE(newRegion(bare, RegionSource::FixedText).style.color, RegionStyle{}.color);

        // A stage template gets the stage box for the source.
        QCOMPARE(newRegion(builtInStageTemplate(), RegionSource::Clock), newStageRegion(RegionSource::Clock));
    }

    // A stage box shows any known source (#397). Other kinds' boxes show only fixed text, and
    // those templates keep "main", where their slides' text goes.
    void whatABoxCanShowAndWhichBoxMustStay()
    {
        QVERIFY(canShowSource(TemplateKind::Stage, RegionSource::Clock));
        QVERIFY(canShowSource(TemplateKind::Stage, RegionSource::FixedText));
        QVERIFY(!canShowSource(TemplateKind::Stage, RegionSource::Unknown));
        for (TemplateKind kind : {TemplateKind::Lyrics, TemplateKind::Scripture, TemplateKind::Title}) {
            QVERIFY(canShowSource(kind, RegionSource::FixedText));
            QVERIFY(!canShowSource(kind, RegionSource::Clock));
            QVERIFY(!canShowSource(kind, RegionSource::CurrentSlide));
        }

        QVERIFY(isRequiredRegion(builtInLyricsTemplate(), "main"));
        QVERIFY(isRequiredRegion(builtInScriptureTemplate(), "main"));
        QVERIFY(!isRequiredRegion(builtInScriptureTemplate(), "reference"));
        QVERIFY(!isRequiredRegion(builtInLyricsTemplate(), "credit"));
        Template stage = builtInStageTemplate();
        stage.regions << TextRegion{"main", "Main", {}, {}};
        QVERIFY(!isRequiredRegion(stage, "main"));
    }

    // #642. Songs and readings fill these boxes in by their ids, so a second one would stay empty.
    void whichBoxesASongOrReadingFillsIn()
    {
        for (TemplateKind kind : {TemplateKind::Lyrics, TemplateKind::Scripture, TemplateKind::Title, TemplateKind::LowerThird})
            QVERIFY(fillsRegion(kind, "main"));
        QVERIFY(!fillsRegion(TemplateKind::Stage, "main"));
        QVERIFY(fillsRegion(TemplateKind::Lyrics, "credit"));
        QVERIFY(!fillsRegion(TemplateKind::Scripture, "credit"));
        QVERIFY(!fillsRegion(TemplateKind::Lyrics, "reference"));
        QVERIFY(!fillsRegion(TemplateKind::Lyrics, "text"));
        for (const Template &t : {builtInScriptureTemplate(), builtInSideBySideScriptureTemplate()}) {
            for (const TextRegion &r : t.regions)
                QVERIFY2(fillsRegion(t.kind, r.id), qPrintable(r.id));
        }
    }

    // A fixed-text box keeps its text in the region's "text" key (#395).
    void aFixedTextBoxRoundTrips()
    {
        Template t;
        t.name = "Stage";
        t.kind = TemplateKind::Stage;
        TextRegion label{"label", "Label", {}, {}, RegionSource::FixedText};
        label.text = "NEXT";
        t.regions << label;
        const QJsonObject region = object(templateToJson(t))["regions"].toArray()[0].toObject();
        QCOMPARE(region["source"].toString(), QStringLiteral("fixed_text"));
        QCOMPARE(region["text"].toString(), QStringLiteral("NEXT"));
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
    }

    // A lyrics template's added text boxes keep their text, names and order through a save, as a
    // stage template's boxes do (#397).
    void aLyricsTemplatesTextBoxesRoundTrip()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        TextRegion box = newRegion(t, RegionSource::FixedText);
        box.name = "Sing along";
        box.text = "Sing!";
        t.regions.prepend(box);
        t.regions[1].name = "Lyrics";
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
        QCOMPARE(r.tmpl->regions[0].text, QStringLiteral("Sing!"));
        QCOMPARE(r.tmpl->regions[1].name, QStringLiteral("Lyrics"));
    }

    // Old templates have no "text" key and read without a warning. A box that has no text and
    // isn't a fixed-text box saves without the key.
    void aTemplateWithoutFixedTextReadsAsBefore()
    {
        const QJsonArray regions{QJsonObject{{"id", "label"}, {"source", "fixed_text"}}};
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->regions[0].text, QString());
        // An empty fixed-text box still saves the key, so it reads back the same.
        const QJsonObject label = object(templateToJson(*r.tmpl))["regions"].toArray()[0].toObject();
        QCOMPARE(label["text"], QJsonValue(""));

        const QJsonObject lyrics = object(templateToJson(builtInLyricsTemplate()))["regions"].toArray()[0].toObject();
        QVERIFY(!lyrics.contains("text"));
    }

    // A box hidden in the stage editor (#522) stays hidden after a save. Old templates have no
    // "hidden" key, so every box in them loads as shown. A shown box saves without the key.
    void aHiddenBoxRoundTrips()
    {
        Template t = builtInStageTemplate();
        t.id = QUuid::createUuid();
        t.regions[1].hidden = true;
        const QJsonArray saved = object(templateToJson(t))["regions"].toArray();
        QCOMPARE(saved[1].toObject()["hidden"], QJsonValue(true));
        QVERIFY(!saved[0].toObject().contains("hidden"));
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);

        const QJsonArray old{QJsonObject{{"id", "clock"}, {"source", "clock"}}};
        const TemplateJsonResult o = templateFromJson(minimal({{"kind", "stage"}, {"regions", old}}));
        QVERIFY2(o.tmpl && o.warnings.isEmpty(), qPrintable(o.error + o.warnings.join('\n')));
        QVERIFY(!o.tmpl->regions[0].hidden);
    }

    // A "hidden": false read from a file is written back as it was. A box hidden and shown
    // again before a save writes no key.
    void aShownBoxKeepsTheHiddenKeyItWasReadWith()
    {
        const QJsonArray regions{QJsonObject{{"id", "clock"}, {"source", "clock"}, {"hidden", false}},
                                 QJsonObject{{"id", "next"}, {"source", "next_slide"}}};
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        Template t = *r.tmpl;
        QJsonArray saved = object(templateToJson(t))["regions"].toArray();
        QCOMPARE(saved[0].toObject()["hidden"], QJsonValue(false));

        t.regions[1].hidden = true;
        t.regions[1].hidden = false;
        saved = object(templateToJson(t))["regions"].toArray();
        QVERIFY(!saved[1].toObject().contains("hidden"));
    }

    // A "hidden" value that isn't true or false is reported, and the box loads as shown.
    void aBadHiddenIsReported()
    {
        const QJsonArray regions{QJsonObject{{"id", "clock"}, {"source", "clock"}, {"hidden", "yes"}}};
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("region \"clock\".hidden"), qPrintable(r.warnings[0]));
        QVERIFY(!r.tmpl->regions[0].hidden);
    }

    void aBadFixedTextIsReported_data()
    {
        QTest::addColumn<QJsonValue>("text");
        QTest::newRow("a number") << QJsonValue(5);
        QTest::newRow("a list") << QJsonValue(QJsonArray{"NEXT"});
        QTest::newRow("too long") << QJsonValue(QString(templatelimits::kTextLength + 1, u'x'));
    }
    void aBadFixedTextIsReported()
    {
        QFETCH(QJsonValue, text);
        const QJsonArray regions{QJsonObject{{"id", "label"}, {"source", "fixed_text"}, {"text", text}}};
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("region \"label\".text"), qPrintable(r.warnings[0]));
        QCOMPARE(r.tmpl->regions[0].text, QString());
    }

    // Fixed text saves and loads as typed, spaces included. Text the reader would refuse
    // isn't saved.
    void fixedTextLoadsAsSaved()
    {
        Template t;
        t.name = "Stage";
        t.kind = TemplateKind::Stage;
        TextRegion label{"label", "Label", {}, {}, RegionSource::FixedText};
        label.text = "  NEXT  ";
        t.regions << label;
        TemplateStore store(*m_library);
        QVERIFY(store.save(t).ok);
        QCOMPARE(store.load(t.id)->region("label")->text, QStringLiteral("  NEXT  "));

        t.regions[0].text = QString(templatelimits::kTextLength + 1, u'x');
        const TemplateStore::Result r = store.save(t);
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains("text"), qPrintable(r.error));
        QCOMPARE(store.load(t.id)->region("label")->text, QStringLiteral("  NEXT  "));
    }

    // Clearing the text in the editor saves empty text, not the text read from the file.
    void aClearedFixedTextReplacesTheOneRead()
    {
        const QJsonArray regions{QJsonObject{{"id", "notes"}, {"source", "notes"}, {"text", "NEXT"}}};
        TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->regions[0].text, QStringLiteral("NEXT"));
        r.tmpl->regions[0].text.clear();
        const QJsonObject out = object(templateToJson(*r.tmpl))["regions"].toArray()[0].toObject();
        QCOMPARE(out["text"], QJsonValue(""));
    }

    // A stage template keeps its background color (#395) in the template's "backgroundColor" key.
    void theStageBackgroundRoundTrips()
    {
        Template t;
        t.name = "Stage";
        t.kind = TemplateKind::Stage;
        t.backgroundColor = "#1a2b3c";
        QCOMPARE(object(templateToJson(t))["backgroundColor"].toString(), QStringLiteral("#1a2b3c"));
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
    }

    // Old templates have no "backgroundColor" key. They read without a warning and stay black. Only
    // a stage template draws a background color, so the others save without the key.
    void aTemplateWithoutABackgroundStaysBlack()
    {
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->backgroundColor, QStringLiteral("#000000"));
        QCOMPARE(builtInStageTemplate().backgroundColor, QStringLiteral("#000000"));
        QCOMPARE(object(templateToJson(*r.tmpl))["backgroundColor"].toString(), QStringLiteral("#000000"));
        QVERIFY(!object(templateToJson(builtInLyricsTemplate())).contains("backgroundColor"));
    }

    void aBadBackgroundIsReported_data()
    {
        QTest::addColumn<QJsonValue>("color");
        QTest::newRow("a name") << QJsonValue("red");
        QTest::newRow("a number") << QJsonValue(0);
        QTest::newRow("short hex") << QJsonValue("#fff");
        // A background color must be opaque, so nothing shows through the output.
        QTest::newRow("with alpha") << QJsonValue("#80ff0000");
    }
    void aBadBackgroundIsReported()
    {
        QFETCH(QJsonValue, color);
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"backgroundColor", color}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("template.backgroundColor"), qPrintable(r.warnings[0]));
        QCOMPARE(r.tmpl->backgroundColor, QStringLiteral("#000000"));
    }

    // A color read from a file is written back, even when the edit returns it to black.
    void aBackgroundSetBackToBlackReplacesTheOneRead()
    {
        TemplateJsonResult r = templateFromJson(minimal({{"backgroundColor", "#336699"}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->backgroundColor, QStringLiteral("#336699"));
        r.tmpl->backgroundColor = "#000000";
        QCOMPARE(object(templateToJson(*r.tmpl))["backgroundColor"].toString(), QStringLiteral("#000000"));
        // Upper-case hex reads as lower-case, as the style colors do.
        r = templateFromJson(minimal({{"backgroundColor", "#ABCDEF"}}));
        QCOMPARE(r.tmpl->backgroundColor, QStringLiteral("#abcdef"));
    }

    // A template's background (#535) is a media asset or a solid color, in the "background" key.
    void theTemplateBackgroundRoundTrips_data()
    {
        QTest::addColumn<BackgroundRef>("background");
        QTest::addColumn<QString>("stored");
        const QUuid asset("{5b0e2a4c-1d3f-4e6a-9b8c-7d6e5f4a3b2c}");
        QTest::newRow("media") << BackgroundRef::media(asset) << QStringLiteral("5b0e2a4c-1d3f-4e6a-9b8c-7d6e5f4a3b2c");
        QTest::newRow("color") << BackgroundRef::solid("#336699") << QStringLiteral("#336699");
    }
    void theTemplateBackgroundRoundTrips()
    {
        QFETCH(BackgroundRef, background);
        QFETCH(QString, stored);
        Template t;
        t.name = "Lyrics";
        t.background = background;
        QCOMPARE(object(templateToJson(t))["background"].toString(), stored);
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
    }

    // Templates from before #535 have no "background" key. They read with none and save without
    // the key, so their JSON doesn't change.
    void aTemplateWithoutABackgroundKeyHasNone()
    {
        const TemplateJsonResult r = templateFromJson(minimal({}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QVERIFY(r.tmpl->background.isNull());
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("background"));
        QVERIFY(builtInLyricsTemplate().background.isNull());
    }

    // Saving writes a background that was read from a file and then cleared as "", not as it was read.
    void aClearedTemplateBackgroundReplacesTheOneRead()
    {
        TemplateJsonResult r = templateFromJson(minimal({{"background", "#336699"}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        r.tmpl->background = {};
        QCOMPARE(object(templateToJson(*r.tmpl))["background"], QJsonValue(""));
        QVERIFY(templateFromJson(templateToJson(*r.tmpl)).tmpl->background.isNull());
    }

    // A stage template draws its own background color, so reading one reports and drops a
    // "background" in its JSON, and the template saves without it.
    void aStageTemplateDropsATemplateBackground()
    {
        const TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"background", "#336699"}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("template.background"), qPrintable(r.warnings[0]));
        QVERIFY(r.tmpl->background.isNull());
        QCOMPARE(object(templateToJson(*r.tmpl))["background"], QJsonValue(""));
    }

    void aBadTemplateBackgroundIsReported_data()
    {
        QTest::addColumn<QJsonValue>("value");
        QTest::newRow("a name") << QJsonValue("red");
        QTest::newRow("a number") << QJsonValue(7);
        QTest::newRow("short hex") << QJsonValue("#fff");
        QTest::newRow("with alpha") << QJsonValue("#80ff0000");
    }
    void aBadTemplateBackgroundIsReported()
    {
        QFETCH(QJsonValue, value);
        const TemplateJsonResult r = templateFromJson(minimal({{"background", value}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("template.background"), qPrintable(r.warnings[0]));
        QVERIFY(r.tmpl->background.isNull());
    }

    // A box's stroke and shadow (#400). Templates saved before #400 have neither key. They load
    // without a warning and draw no stroke or box shadow.
    void aTemplateWithoutBoxStrokeOrShadowDrawsNone()
    {
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", QJsonArray{QJsonObject{
            {"id", "main"}, {"fill", QJsonObject{{"enabled", true}}}}}}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        const RegionStyle &s = r.tmpl->regions[0].style;
        QVERIFY(!s.boxStroke.enabled);
        QVERIFY(!s.boxShadow.enabled);
        // Off, but set so that turning it on shows a shadow straight away, not one hidden right
        // behind the box.
        QVERIFY(s.boxShadow.opacity > 0 && s.boxShadow.blur > 0 && s.boxShadow.offset > 0);
        for (const Template &t : builtInTemplates()) {
            for (const TextRegion &region : t.regions) {
                QVERIFY(!region.style.boxStroke.enabled);
                QVERIFY(!region.style.boxShadow.enabled);
            }
        }
    }

    // Templates saved before #402 have neither key. Their fill is behind the whole box, and their text
    // doesn't grow. The built-in templates look the same as before.
    void aTemplateWithoutTheLineFillOrGrowthHasNeither()
    {
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", QJsonArray{QJsonObject{
            {"id", "main"}, {"fill", QJsonObject{{"enabled", true}}}}}}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QVERIFY(!r.tmpl->regions[0].style.fill.lines);
        QVERIFY(!r.tmpl->regions[0].style.growToFit);
        for (const Template &t : builtInTemplates()) {
            for (const TextRegion &region : t.regions)
                QVERIFY(!region.style.fill.lines && !region.style.growToFit);
        }
    }

    // A template saved before #600 has no "list" key, and none of its boxes is a list. The built-in templates
    // have no lists either.
    void aTemplateWithoutTheListKeyHasNoLists()
    {
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", QJsonArray{QJsonObject{{"id", "main"}}}}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->regions[0].style.list, TextList::None);
        for (const Template &t : builtInTemplates()) {
            for (const TextRegion &region : t.regions)
                QCOMPARE(region.style.list, TextList::None);
        }
    }

    // Files store the list by name (#600).
    void theListIsStoredByName()
    {
        const std::pair<TextList, const char *> names[]{{TextList::None, "none"}, {TextList::Bullet, "bullet"},
                                                        {TextList::Number, "number"}};
        for (const auto &[list, name] : names) {
            RegionStyle style;
            style.list = list;
            QCOMPARE(regionStyleToJson(style).value("list"), QJsonValue(name));
            QStringList warnings;
            QCOMPARE(applyRegionProperties({}, {{"list", name}}, "main", &warnings).list, list);
            QCOMPARE(warnings, QStringList());
        }
    }

    // A template saved before #599 has no "scroll" key, and none of its text scrolls. Files store the direction by
    // name.
    void theScrollIsStoredByNameAndAMissingKeyMeansNone()
    {
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", QJsonArray{QJsonObject{{"id", "main"}}}}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->regions[0].style.scroll.direction, ScrollDirection::None);
        QCOMPARE(r.tmpl->regions[0].style.scroll.speed, 0.1);
        const std::pair<ScrollDirection, const char *> names[]{
            {ScrollDirection::None, "none"}, {ScrollDirection::Left, "left"}, {ScrollDirection::Right, "right"}};
        for (const auto &[direction, name] : names) {
            RegionStyle style;
            style.scroll = {direction, 0.2};
            const QJsonObject stored{{"direction", name}, {"speed", 0.2}};
            QCOMPARE(regionStyleToJson(style).value("scroll"), QJsonValue(stored));
            QStringList warnings;
            QCOMPARE(applyRegionProperties({}, {{"scroll", stored}}, "main", &warnings).scroll, style.scroll);
            QCOMPARE(warnings, QStringList());
        }
    }

    // A stage template keeps its shape (#437) and a list pasted onto one of its boxes (#600), although the stage
    // doesn't draw the list.
    void aStageTemplateKeepsItsShapeAndAList()
    {
        Template t = builtInStageTemplate();
        t.shape = {4, 3};
        t.regions[0].style.list = TextList::Number;
        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->shape.name(), QStringLiteral("4:3"));
        QCOMPARE(r.tmpl->regions[0].style.list, TextList::Number);
    }

    // The Scaling control's three choices (#402).
    void textScalingIsReadFromTheStyle()
    {
        RegionStyle s;
        QCOMPARE(textScaling(s), TextScaling::ShrinkToFit);
        s.minSize = s.maxSize;
        QCOMPARE(textScaling(s), TextScaling::Fixed);
        s.growToFit = true;
        QCOMPARE(textScaling(s), TextScaling::FillBox);
        s.minSize = 0.02;
        QCOMPARE(textScaling(s), TextScaling::FillBox);

        QCOMPARE(textScalingFromName("shrink"), std::optional(TextScaling::ShrinkToFit));
        QCOMPARE(textScalingFromName("fixed"), std::optional(TextScaling::Fixed));
        QCOMPARE(textScalingFromName("fill"), std::optional(TextScaling::FillBox));
        QCOMPARE(textScalingFromName("Fill"), std::nullopt);
        for (const char *name : {"shrink", "fixed", "fill"})
            QCOMPARE(textScalingName(*textScalingFromName(name)), QLatin1String(name));
    }

    void choosingAScalingSetsTheSmallestSizeAndGrowth_data()
    {
        QTest::addColumn<double>("minSize");
        QTest::addColumn<bool>("grows");
        QTest::addColumn<double>("baseMinSize");
        QTest::addColumn<TextScaling>("chosen");
        QTest::addColumn<double>("newMinSize");
        QTest::addColumn<bool>("newGrows");
        // The text size is 0.06 throughout.
        QTest::newRow("shrink to fixed") << 0.02 << false << 0.02 << TextScaling::Fixed << 0.06 << false;
        QTest::newRow("shrink to fill keeps the smallest size") << 0.05 << false << 0.02 << TextScaling::FillBox << 0.05 << true;
        QTest::newRow("shrink again changes nothing") << 0.05 << false << 0.02 << TextScaling::ShrinkToFit << 0.05 << false;
        QTest::newRow("fill to shrink keeps the smallest size") << 0.05 << true << 0.02 << TextScaling::ShrinkToFit << 0.05 << false;
        QTest::newRow("fill to fixed") << 0.05 << true << 0.02 << TextScaling::Fixed << 0.06 << false;
        QTest::newRow("fixed to shrink takes the base's") << 0.06 << false << 0.02 << TextScaling::ShrinkToFit << 0.02 << false;
        QTest::newRow("fixed to fill takes the base's") << 0.06 << false << 0.02 << TextScaling::FillBox << 0.02 << true;
        QTest::newRow("fixed over a fixed base") << 0.06 << false << 0.06 << TextScaling::FillBox << 0.035 << true;
        QTest::newRow("fixed over a larger base") << 0.06 << false << 0.08 << TextScaling::ShrinkToFit << 0.035 << false;
        QTest::newRow("fill that couldn't shrink") << 0.06 << true << 0.06 << TextScaling::ShrinkToFit << 0.035 << false;
    }

    void choosingAScalingSetsTheSmallestSizeAndGrowth()
    {
        QFETCH(double, minSize);
        QFETCH(bool, grows);
        QFETCH(double, baseMinSize);
        QFETCH(TextScaling, chosen);
        QFETCH(double, newMinSize);
        QFETCH(bool, newGrows);
        RegionStyle style;
        style.color = QStringLiteral("#123456");
        style.maxSize = 0.06;
        style.minSize = minSize;
        style.growToFit = grows;
        RegionStyle base;
        base.minSize = baseMinSize;
        RegionStyle expected = style;
        expected.minSize = newMinSize;
        expected.growToFit = newGrows;
        QVERIFY(withTextScaling(style, chosen, base) == expected);
    }

    // The box pads its text when it draws a fill or a stroke, so text doesn't overlap a stroke that
    // has no fill behind it.
    void theBoxPadsTextWhenItDrawsAnything()
    {
        RegionStyle s;
        s.fill.padding = 0.03;
        QCOMPARE(s.boxPadding(), 0.0);
        s.boxStroke.enabled = true;
        QCOMPARE(s.boxPadding(), 0.03);
        s.boxStroke.enabled = false;
        s.fill.enabled = true;
        QCOMPARE(s.boxPadding(), 0.03);
        // A stroke 0 wide draws nothing, so it gets no padding either.
        s.fill.enabled = false;
        s.boxStroke = {true, QStringLiteral("#ffffff"), 0.0};
        QCOMPARE(s.boxPadding(), 0.0);
        // A shadow alone gets no padding, since it draws no edge to keep text off.
        s.fill.enabled = false;
        s.boxShadow.enabled = true;
        QCOMPARE(s.boxPadding(), 0.0);
    }

    void aBadBoxStrokeOrShadowIsReported_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QString>("where");
        QTest::newRow("stroke not an object") << "boxStroke" << QJsonValue("thick") << "boxStroke";
        QTest::newRow("stroke enabled") << "boxStroke" << QJsonValue(QJsonObject{{"enabled", "yes"}}) << "boxStroke.enabled";
        QTest::newRow("stroke color") << "boxStroke" << QJsonValue(QJsonObject{{"color", "red"}}) << "boxStroke.color";
        QTest::newRow("stroke too wide") << "boxStroke" << QJsonValue(QJsonObject{{"width", 0.2}}) << "boxStroke.width";
        QTest::newRow("stroke negative") << "boxStroke" << QJsonValue(QJsonObject{{"width", -0.01}}) << "boxStroke.width";
        QTest::newRow("shadow enabled") << "boxShadow" << QJsonValue(QJsonObject{{"enabled", 1}}) << "boxShadow.enabled";
        QTest::newRow("shadow color") << "boxShadow" << QJsonValue(QJsonObject{{"color", "#fff"}}) << "boxShadow.color";
        QTest::newRow("shadow opacity") << "boxShadow" << QJsonValue(QJsonObject{{"opacity", 1.5}}) << "boxShadow.opacity";
        QTest::newRow("shadow blur") << "boxShadow" << QJsonValue(QJsonObject{{"blur", 2}}) << "boxShadow.blur";
        QTest::newRow("shadow offset") << "boxShadow" << QJsonValue(QJsonObject{{"offset", 0.5}}) << "boxShadow.offset";
        QTest::newRow("rotation too far") << "rotation" << QJsonValue(181) << "rotation";
        QTest::newRow("rotation not a number") << "rotation" << QJsonValue("left") << "rotation";
        QTest::newRow("fill behind the lines") << "fill" << QJsonValue(QJsonObject{{"lines", "yes"}}) << "fill.lines";
        QTest::newRow("text that grows") << "growToFit" << QJsonValue(1) << "growToFit";
        QTest::newRow("an unknown list") << "list" << QJsonValue("letters") << "list";
        QTest::newRow("an unknown scroll direction") << "scroll" << QJsonValue(QJsonObject{{"direction", "up"}}) << "scroll.direction";
        QTest::newRow("a scroll that is too slow") << "scroll" << QJsonValue(QJsonObject{{"speed", 0.01}}) << "scroll.speed";
        QTest::newRow("a scroll that is too fast") << "scroll" << QJsonValue(QJsonObject{{"speed", 0.6}}) << "scroll.speed";
        QTest::newRow("a scroll that isn't an object") << "scroll" << QJsonValue("left") << "scroll";
        QTest::newRow("flip across") << "flipH" << QJsonValue(1) << "flipH";
        QTest::newRow("flip down") << "flipV" << QJsonValue("yes") << "flipV";
    }
    void aBadBoxStrokeOrShadowIsReported()
    {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QFETCH(QString, where);
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", QJsonArray{QJsonObject{
            {"id", "main"}, {key, value}}}}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains(where), qPrintable(r.warnings[0]));
        QCOMPARE(r.tmpl->regions[0].style, RegionStyle{});
    }

    // A text box added to a template gets its own frame, so it doesn't get the main box's rotation or
    // flips (#401).
    void anAddedTextBoxStartsUpright()
    {
        Template t = builtInLyricsTemplate();
        t.regions[0].style.rotation = 90;
        t.regions[0].style.flipH = true;
        t.regions[0].style.flipV = true;
        const TextRegion added = newRegion(t, RegionSource::FixedText);
        QCOMPARE(added.style.rotation, 0.0);
        QVERIFY(!added.style.flipH && !added.style.flipV);
    }

    // All of an upright box stays on the output. Only the center of a turned box has to (#401), so a
    // strip turned by 90 degrees can reach the left edge.
    void aTurnedBoxMayStickOutPastTheEdge_data()
    {
        QTest::addColumn<QJsonObject>("region");
        QTest::addColumn<bool>("allowed");
        const auto region = [](double x, double y, double w, double h, double rotation) {
            return QJsonObject{{"id", "main"}, {"rotation", rotation},
                               {"frame", QJsonObject{{"x", x}, {"y", y}, {"w", w}, {"h", h}}}};
        };
        QTest::newRow("upright, past the left") << region(-0.2, 0.4, 0.5, 0.1, 0) << false;
        QTest::newRow("upright, past the top") << region(0.2, -0.1, 0.5, 0.3, 0) << false;
        QTest::newRow("upright, past the right") << region(0.6, 0.4, 0.5, 0.1, 0) << false;
        QTest::newRow("turned, past the left") << region(-0.2, 0.4, 0.5, 0.1, 90) << true;
        QTest::newRow("turned, past the right") << region(0.7, 0.4, 0.5, 0.1, -90) << true;
        QTest::newRow("turned, center past the left") << region(-0.3, 0.4, 0.5, 0.1, 90) << false;
        QTest::newRow("turned, center past the bottom") << region(0.2, 0.95, 0.5, 0.2, 30) << false;
    }
    void aTurnedBoxMayStickOutPastTheEdge()
    {
        QFETCH(QJsonObject, region);
        QFETCH(bool, allowed);
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", QJsonArray{region}}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        const QJsonObject f = region["frame"].toObject();
        const QRectF asked(f["x"].toDouble(), f["y"].toDouble(), f["w"].toDouble(), f["h"].toDouble());
        QCOMPARE(r.tmpl->regions[0].style.frame, allowed ? asked : RegionStyle{}.frame);
        QCOMPARE(r.warnings.size(), allowed ? 0 : 1);
        if (!allowed)
            QVERIFY2(r.warnings[0].contains("\"main\".frame"), qPrintable(r.warnings[0]));
    }

    // The template's frame is allowed with the template's rotation. When a slide turns the box upright,
    // that frame may not be allowed, so it moves the least distance onto the output (#401).
    void aSlideThatTurnsABoxUprightKeepsItOnTheOutput()
    {
        Template t = builtInLyricsTemplate();
        t.regions[0].style.rotation = 90;
        t.regions[0].style.frame = QRectF(-0.2, 0.4, 0.5, 0.1);
        const auto layer = [](const QJsonObject &main) { return QJsonObject{{"regions", QJsonObject{{"main", main}}}}; };
        QStringList warnings;
        RegionStyle s = *effectiveStyle(t, "main", layer({{"rotation", 0}}), &warnings);
        QCOMPARE(s.rotation, 0.0);
        QCOMPARE(s.frame, QRectF(0, 0.4, 0.5, 0.1));
        QCOMPARE(warnings.size(), 1);

        // The rule applies to the final style, so an item can move the box and its slide can turn it.
        t = builtInLyricsTemplate();
        warnings.clear();
        s = *effectiveStyle(t, "main", {layer({{"frame", QJsonObject{{"x", -0.2}, {"y", 0.4}, {"w", 0.5}, {"h", 0.1}}}}),
                                        layer({{"rotation", 90}})}, &warnings);
        QCOMPARE(s.frame, QRectF(-0.2, 0.4, 0.5, 0.1));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void aFrameMovesTheLeastDistanceOntoTheOutput()
    {
        // An allowed frame is unchanged.
        QCOMPARE(frameKeptOnOutput(QRectF(0.3, 0.2, 0.7, 0.8), 0), QRectF(0.3, 0.2, 0.7, 0.8));
        QCOMPARE(frameKeptOnOutput(QRectF(-0.2, 0.4, 0.5, 0.1), 90), QRectF(-0.2, 0.4, 0.5, 0.1));
        QCOMPARE(frameKeptOnOutput(QRectF(0.75, -0.02, 0.5, 0.1), 0), QRectF(0.5, 0, 0.5, 0.1));
        QCOMPARE(frameKeptOnOutput(QRectF(-0.4, 0.99, 0.5, 0.1), 45), QRectF(-0.25, 0.95, 0.5, 0.1));
    }

    // #642. A copy of a box is moved a little, so that both can be seen.
    void aCopysFrameIsNudgedRightAndDown()
    {
        QCOMPARE(nudgedFrame(QRectF(0.1, 0.2, 0.3, 0.1), 0), QRectF(0.12, 0.22, 0.3, 0.1));
        // Where there's no room, it moves the other way on that axis.
        QCOMPARE(nudgedFrame(QRectF(0.7, 0.2, 0.3, 0.1), 0), QRectF(0.68, 0.22, 0.3, 0.1));
        QCOMPARE(nudgedFrame(QRectF(0.7, 0.9, 0.3, 0.1), 0), QRectF(0.68, 0.88, 0.3, 0.1));
        // With little room on both sides, it moves as far as it can. A box as large as the slide can't move.
        QCOMPARE(nudgedFrame(QRectF(0.002, 0, 0.99, 1), 0), QRectF(0.01, 0, 0.99, 1));
        // A turned box can stick out past the edge.
        QCOMPARE(nudgedFrame(QRectF(0.7, 0.9, 0.3, 0.1), 45), QRectF(0.72, 0.92, 0.3, 0.1));
        for (const QRectF &frame : {QRectF(1.0 / 3, 0.1, 2.0 / 3, 0.9), QRectF(0.015, 0.98, 0.97, 0.02)})
            QVERIFY(frameAllowed(nudgedFrame(frame, 0), 0));
    }

    // #362: which of a song's slides show the credit region.
    void theCreditSlidesRoundTrip()
    {
        const QList<std::pair<CreditSlides, QString>> all = {
            {CreditSlides::None, "none"}, {CreditSlides::First, "first"},
            {CreditSlides::Last, "last"}, {CreditSlides::FirstAndLast, "first_and_last"},
        };
        for (const auto &[slides, name] : all) {
            Template t = builtInLyricsTemplate();
            t.creditSlides = slides;
            t.regions << creditRegion(t);
            QCOMPARE(object(templateToJson(t))["creditSlides"].toString(), name);
            const TemplateJsonResult r = templateFromJson(templateToJson(t));
            QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
            QCOMPARE(r.tmpl->creditSlides, slides);
        }
    }

    // Older templates have no credit. A value this version doesn't know reads as none, and the
    // reader reports it.
    void aMissingOrUnknownCreditShowsNone()
    {
        TemplateJsonResult r = templateFromJson(minimal());
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->creditSlides, CreditSlides::None);
        QCOMPARE(builtInLyricsTemplate().creditSlides, CreditSlides::None);

        r = templateFromJson(minimal({{"creditSlides", "every"}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.tmpl->creditSlides, CreditSlides::None);
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("creditSlides"), qPrintable(r.warnings[0]));
    }

    // The reader reports a credit that couldn't show, because the template is another kind or
    // has no credit region, and reads it as none. A hand-edited or imported template then
    // doesn't lose its credit without a warning.
    void aCreditThatCantShowIsReported()
    {
        const QJsonArray mainOnly{QJsonObject{{"id", "main"}}};
        TemplateJsonResult r = templateFromJson(minimal({{"kind", "lyrics"}, {"creditSlides", "first"}, {"regions", mainOnly}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.tmpl->creditSlides, CreditSlides::None);
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("no credit region"), qPrintable(r.warnings[0]));

        const QJsonArray withCredit{QJsonObject{{"id", "main"}}, QJsonObject{{"id", "credit"}}};
        r = templateFromJson(minimal({{"kind", "scripture"}, {"creditSlides", "last"}, {"regions", withCredit}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.tmpl->creditSlides, CreditSlides::None);
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("lyrics"), qPrintable(r.warnings[0]));

        r = templateFromJson(minimal({{"kind", "lyrics"}, {"creditSlides", "last"}, {"regions", withCredit}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->creditSlides, CreditSlides::Last);
    }

    // The region a template gets when its credit is turned on is a strip along the bottom of
    // the safe area. It uses the lyrics' font and color, but smaller and lighter.
    void theCreditRegionSitsAlongTheBottomOfTheSafeArea()
    {
        Template t = builtInLyricsTemplate();
        t.safeAreaX = 0.1;
        t.safeAreaY = 0.05;
        t.regions[0].style.fontFamily = "Avenir Next";
        t.regions[0].style.color = "#ffeedd";
        // The credit line copies the main region's text style but not its box (#400).
        t.regions[0].style.fill.enabled = true;
        t.regions[0].style.boxStroke.enabled = true;
        t.regions[0].style.boxShadow.enabled = true;
        t.regions[0].style.rotation = 90;
        t.regions[0].style.flipH = true;
        t.regions[0].style.flipV = true;
        t.regions[0].style.growToFit = true;
        t.regions[0].style.list = TextList::Bullet;
        t.regions[0].style.scroll = {ScrollDirection::Left, 0.3};
        const TextRegion credit = creditRegion(t);
        QVERIFY(!credit.style.growToFit);
        QCOMPARE(credit.style.list, TextList::None);
        QCOMPARE(credit.style.scroll, Scroll{});
        QCOMPARE(credit.style.rotation, 0.0);
        QVERIFY(!credit.style.flipH && !credit.style.flipV);
        QCOMPARE(credit.style.fill, BoxFill{});
        QCOMPARE(credit.style.boxStroke, BoxStroke{});
        QCOMPARE(credit.style.boxShadow, RegionStyle{}.boxShadow);
        QCOMPARE(credit.id, QStringLiteral("credit"));
        QCOMPARE(credit.name, QStringLiteral("Credit"));
        QCOMPARE(credit.style.frame.left(), 0.1);
        QCOMPARE(credit.style.frame.right(), 0.9);
        QCOMPARE(credit.style.frame.bottom(), 0.95);
        QVERIFY(credit.style.frame.height() > 0 && credit.style.frame.height() <= 0.12);
        // Five lines fit at the smallest size (a line is about 1.2 times the font size), so a
        // long list of writers and publishers doesn't push the license line off.
        QVERIFY(credit.style.frame.height() >= 5 * 1.2 * credit.style.minSize);
        QCOMPARE(credit.style.fontFamily, QStringLiteral("Avenir Next"));
        QCOMPARE(credit.style.color, QStringLiteral("#ffeedd"));
        QCOMPARE(credit.style.vAlign, VAlign::Bottom);
        QVERIFY(credit.style.maxSize < t.regions[0].style.minSize);
        QCOMPARE(credit.style.weight, 400);
    }

    void aRegionWithoutASourceShowsTheSlide()
    {
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", QJsonArray{QJsonObject{{"id", "main"}}}}}));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->regions[0].source, RegionSource::CurrentSlide);
    }

    // Later versions add sources (a countdown); this one draws nothing there and keeps the name.
    void anUnknownSourceIsReportedAndKept()
    {
        const QJsonArray regions{QJsonObject{{"id", "timer"}, {"source", "countdown"}},
                                 QJsonObject{{"id", "odd"}, {"source", 5}}};
        TemplateJsonResult r = templateFromJson(minimal({{"kind", "stage"}, {"regions", regions}}));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.tmpl->regions.size(), 2);
        QCOMPARE(r.tmpl->regions[0].source, RegionSource::Unknown);
        QCOMPARE(r.tmpl->regions[1].source, RegionSource::Unknown);
        // Kept as they are, not replaced, so they don't stop a save (below).
        QVERIFY2(r.warnings.isEmpty(), qPrintable(r.warnings.join('\n')));
        QCOMPARE(r.kept.size(), 2);
        QVERIFY2(r.kept[0].contains("\"countdown\""), qPrintable(r.kept[0]));

        r.tmpl->regions[0].style.color = "#000000";   // an edit, then a save
        const QJsonArray out = object(templateToJson(*r.tmpl))["regions"].toArray();
        QCOMPARE(out[0]["source"].toString(), QStringLiteral("countdown"));
        QCOMPARE(out[1]["source"].toInt(), 5);
        QCOMPARE(out[0]["color"].toString(), QStringLiteral("#000000"));

        TemplateStore store(*m_library);
        const TemplateStore::Result saved = store.save(*r.tmpl);
        QVERIFY2(saved.ok, qPrintable(saved.error));
        QStringList warnings;
        const std::optional<Template> loaded = store.load(r.tmpl->id, &warnings);
        QVERIFY(loaded);
        QCOMPARE(loaded->regions[0].source, RegionSource::Unknown);
        QCOMPARE(loaded->regions[0].extra["source"].toString(), QStringLiteral("countdown"));
        QCOMPARE(warnings.size(), 2);   // the library logs what it can't draw
    }

    // The frames are the old fixed stage layout's, measured at 1920x1080 (to within its pixel
    // rounding), so nothing on the stage moved when it started drawing from templates.
    void theDefaultStageTemplateIsTheOldLayout()
    {
        const Template t = builtInStageTemplate();
        QCOMPARE(t.id, builtInStageTemplateId());
        QCOMPARE(t.kind, TemplateKind::Stage);
        QCOMPARE(t.name, QStringLiteral("Default"));
        // The editor's guide sits on the frames' margin, not the lyrics' wider one.
        QCOMPARE(t.safeAreaX, 0.016875);
        QCOMPARE(t.safeAreaY, 0.03);
        struct Expected {
            QString id;
            RegionSource source;
            QRectF frame;
        };
        const QList<Expected> expected = {
            // The title starts where it did after a "Verse 1" pill; a longer label shrinks to fit.
            {"group", RegionSource::GroupName, {0.016875, 0.03, 0.115, 0.0743}},
            {"title", RegionSource::ItemTitle, {0.140312, 0.03, 0.668229, 0.0743}},
            {"clock", RegionSource::Clock, {0.81, 0.03, 0.173125, 0.0743}},
            // Covers the end of a long title while a timer is up (#372).
            {"timer", RegionSource::Timer, {0.62, 0.03, 0.18, 0.0743}},
            {"current", RegionSource::CurrentSlide, {0.016875, 0.12537, 0.96625, 0.533333}},
            {"next", RegionSource::NextSlide, {0.016875, 0.703148, 0.96625, 0.266667}},
            // The Message box is last, so a message draws over the next slide (#373).
            {"message", RegionSource::Message, {0.016875, 0.8, 0.96625, 0.17}},
        };
        QCOMPARE(t.regions.size(), expected.size());
        for (qsizetype i = 0; i < expected.size(); ++i) {
            QCOMPARE(t.regions[i].id, expected[i].id);
            QCOMPARE(t.regions[i].source, expected[i].source);
            QCOMPARE(t.regions[i].style.frame, expected[i].frame);
        }
        const RegionStyle &current = t.region("current")->style;
        QCOMPARE(current.maxSize, 0.10);
        QCOMPARE(current.minSize, 0.025);
        QCOMPARE(current.hAlign, HAlign::Left);
        QCOMPARE(current.vAlign, VAlign::Top);
        QCOMPARE(t.region("next")->style.color, QStringLiteral("#e8b04a"));
        QCOMPARE(t.region("title")->style.color, QStringLiteral("#9aa4b2"));
        QCOMPARE(t.region("clock")->style.fontFamily, QStringLiteral("Menlo"));
        // The old header left the family unset: the platform's font.
        QCOMPARE(t.region("group")->style.fontFamily, QString());
        QCOMPARE(t.region("title")->style.fontFamily, QString());
        QCOMPARE(t.region("clock")->style.hAlign, HAlign::Right);

        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
    }

    // #363: the built-in Title template draws text items with the Lyrics template's look, as before
    // title templates existed. Text items look the same until the operator picks another template.
    void theBuiltInTitleTemplateHasTheLyricsLook()
    {
        const Template t = builtInTitleTemplate();
        QCOMPARE(t.id, builtInTitleTemplateId());
        QCOMPARE(t.id, QUuid::fromString(QStringLiteral("3a8d5e21-6b4f-4c9e-8d17-b2f0c64e9a53")));
        QCOMPARE(t.kind, TemplateKind::Title);
        QCOMPARE(t.name, QStringLiteral("Title"));
        Template lyricsLook = builtInLyricsTemplate();
        lyricsLook.id = t.id;
        lyricsLook.name = t.name;
        lyricsLook.kind = t.kind;
        compareTemplates(t, lyricsLook);
        QCOMPARE(t.creditSlides, CreditSlides::None);

        QVERIFY(isBuiltInTemplate(t.id));
        QCOMPARE(builtInTemplate(t.id)->name, QStringLiteral("Title"));
        QCOMPARE(builtInTemplateFor(TemplateKind::Title).id, t.id);
        QVERIFY(templateSet({}).contains(t.id));

        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);
    }

    // #385: the built-in Lower Third template draws a lower bar with a filled box and no
    // full-screen background.
    void theBuiltInLowerThirdTemplateDrawsALowerBar()
    {
        const Template t = builtInLowerThirdTemplate();
        QCOMPARE(t.id, builtInLowerThirdTemplateId());
        QCOMPARE(t.kind, TemplateKind::LowerThird);
        QCOMPARE(t.name, QStringLiteral("Lower Third"));
        QCOMPARE(t.regions.size(), 1);
        QCOMPARE(t.regions[0].id, QStringLiteral("main"));
        QVERIFY(t.regions[0].style.frame.top() >= 0.7);
        QVERIFY(t.regions[0].style.fill.enabled);
        QVERIFY(t.background.isNull());
        QVERIFY(isBuiltInTemplate(t.id));
        QCOMPARE(builtInTemplate(t.id)->name, QStringLiteral("Lower Third"));
        QCOMPARE(builtInTemplateFor(TemplateKind::LowerThird).id, t.id);
        QVERIFY(templateSet({}).contains(t.id));
        QVERIFY(isRequiredRegion(t, "main"));
        QVERIFY(canShowSource(TemplateKind::LowerThird, RegionSource::FixedText));
        QVERIFY(!canShowSource(TemplateKind::LowerThird, RegionSource::Clock));

        const TemplateJsonResult r = templateFromJson(templateToJson(t));
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        compareTemplates(*r.tmpl, t);

        // Lower-third templates are overlays, so a full-screen background in JSON is dropped.
        const TemplateJsonResult withBg = templateFromJson(minimal({{"kind", "lower_third"}, {"background", "#336699"}}));
        QVERIFY2(withBg.tmpl, qPrintable(withBg.error));
        QCOMPARE(withBg.warnings.size(), 1);
        QVERIFY2(withBg.warnings[0].contains("lower-third"), qPrintable(withBg.warnings[0]));
        QVERIFY(withBg.tmpl->background.isNull());
    }

    // #387: lower-third routing ("main", "livestream", "both") round-trips on lower-third templates
    // and in item overrides, defaults to "both" on older files, and warns on invalid values.
    void lowerThirdRouteRoundTripsAndReportsBadValues()
    {
        QCOMPARE(builtInLowerThirdTemplate().lowerThirdRoute, LowerThirdRoute::Both);
        QVERIFY(routesToMain(LowerThirdRoute::Main) && !routesToLivestream(LowerThirdRoute::Main));
        QVERIFY(!routesToMain(LowerThirdRoute::Livestream) && routesToLivestream(LowerThirdRoute::Livestream));
        QVERIFY(routesToMain(LowerThirdRoute::Both) && routesToLivestream(LowerThirdRoute::Both));

        for (const auto &[route, name] : QList<std::pair<LowerThirdRoute, QString>>{
                 {LowerThirdRoute::Main, "main"},
                 {LowerThirdRoute::Livestream, "livestream"},
                 {LowerThirdRoute::Both, "both"}}) {
            Template t = builtInLowerThirdTemplate();
            t.id = QUuid::createUuid();
            t.name = QStringLiteral("Route ") + name;
            t.lowerThirdRoute = route;
            const QJsonObject obj = object(templateToJson(t));
            QCOMPARE(obj["lowerThirdRoute"].toString(), name);
            const TemplateJsonResult r = templateFromJson(templateToJson(t));
            QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
            QCOMPARE(r.tmpl->lowerThirdRoute, route);
        }

        // Older lower-third template without the key defaults to Both cleanly; lyrics omits the key.
        const TemplateJsonResult older = templateFromJson(minimal({{"kind", "lower_third"}}));
        QVERIFY2(older.tmpl && older.warnings.isEmpty(), qPrintable(older.error + older.warnings.join('\n')));
        QCOMPARE(older.tmpl->lowerThirdRoute, LowerThirdRoute::Both);
        QVERIFY(!object(templateToJson(builtInLyricsTemplate())).contains("lowerThirdRoute"));

        // Invalid route or route on a non-lower-third template warns and defaults to Both.
        const TemplateJsonResult bad = templateFromJson(minimal({{"kind", "lower_third"}, {"lowerThirdRoute", "stage"}}));
        QVERIFY2(bad.tmpl, qPrintable(bad.error));
        QCOMPARE(bad.warnings.size(), 1);
        QCOMPARE(bad.tmpl->lowerThirdRoute, LowerThirdRoute::Both);

        const TemplateJsonResult wrongKind = templateFromJson(minimal({{"kind", "lyrics"}, {"lowerThirdRoute", "livestream"}}));
        QVERIFY2(wrongKind.tmpl, qPrintable(wrongKind.error));
        QCOMPARE(wrongKind.warnings.size(), 1);
        QCOMPARE(wrongKind.tmpl->lowerThirdRoute, LowerThirdRoute::Both);
        // Saving a non-lower-third template loaded with a stray lowerThirdRoute strips the key and succeeds.
        TemplateStore store(*m_library);
        Template repaired = *wrongKind.tmpl;
        repaired.id = QUuid();
        QVERIFY2(store.save(repaired).ok, qPrintable(store.save(repaired).error));
        QVERIFY(!object(templateToJson(repaired)).contains("lowerThirdRoute"));

        // Item override helpers round-trip, clear on nullopt, warn on invalid values, and survive resetAll.
        QJsonObject ov;
        QCOMPARE(overrides::lowerThirdRoute(ov), std::nullopt);
        overrides::setLowerThirdRoute(ov, LowerThirdRoute::Livestream);
        QCOMPARE(overrides::lowerThirdRoute(ov), std::optional(LowerThirdRoute::Livestream));
        overrides::resetAll(ov);
        QCOMPARE(overrides::lowerThirdRoute(ov), std::optional(LowerThirdRoute::Livestream));
        overrides::setLowerThirdRoute(ov, std::nullopt);
        QVERIFY(!ov.contains("lowerThirdRoute"));
        ov["lowerThirdRoute"] = "projector";
        QStringList warnings;
        QCOMPARE(overrides::lowerThirdRoute(ov, &warnings), std::nullopt);
        QCOMPARE(warnings.size(), 1);
    }

    // #140: a stage output's setting never leaves it without a layout.
    void aStageOutputFallsBackToTheDefaultAndSaysWhy()
    {
        Template mine = builtInStageTemplate();
        mine.id = QUuid::createUuid();
        mine.name = "Band";
        mine.regions.removeLast();
        Template lyrics = builtInLyricsTemplate();
        lyrics.id = QUuid::createUuid();
        lyrics.name = "Big words";
        const TemplateSet set = templateSet({mine, lyrics});

        const TemplateChoice unset = chooseStageTemplate(set, QString());
        QCOMPARE(unset.tmpl.id, builtInStageTemplateId());
        QVERIFY(unset.problem.isEmpty());

        const TemplateChoice chosen = chooseStageTemplate(set, mine.id.toString(QUuid::WithoutBraces));
        QCOMPARE(chosen.tmpl, mine);
        QVERIFY(chosen.problem.isEmpty());

        const TemplateChoice missing = chooseStageTemplate(set, QUuid::createUuid().toString());
        QCOMPARE(missing.tmpl, builtInStageTemplate());
        QVERIFY2(missing.problem.contains("isn't in the library"), qPrintable(missing.problem));

        const TemplateChoice notStage = chooseStageTemplate(set, lyrics.id.toString());
        QCOMPARE(notStage.tmpl, builtInStageTemplate());
        QVERIFY2(notStage.problem.contains("\"Big words\" isn't a stage template"), qPrintable(notStage.problem));

        // A saved value that isn't an id at all is a problem too, not a quiet "use Default".
        const TemplateChoice garbled = chooseStageTemplate(set, "not-an-id");
        QCOMPARE(garbled.tmpl, builtInStageTemplate());
        QVERIFY2(garbled.problem.contains("\"not-an-id\" isn't a template id"), qPrintable(garbled.problem));
    }

    void aMessageBoxKeepsItsClockFormat()
    {
        Template t = builtInStageTemplate();
        t.region("message")->clock = ClockFormat{true, false, false};
        const TemplateJsonResult read = templateFromJson(templateToJson(t));
        QVERIFY2(read.tmpl, qPrintable(read.error));
        QCOMPARE(read.tmpl->region("message")->clock, t.region("message")->clock);
    }

    // The stage draws messages (#373), so it can draw a layout with only a Message box.
    void aMessageOnlyStageTemplateIsDrawn()
    {
        Template t = builtInStageTemplate();
        t.id = QUuid::createUuid();
        t.regions = {newStageRegion(RegionSource::Message)};
        const TemplateChoice choice = chooseStageTemplate(templateSet({t}), t.id.toString());
        QCOMPARE(choice.tmpl, t);
        QVERIFY(choice.problem.isEmpty());
    }

    // A stage template that draws nothing would black out the stage. That happens when all its
    // regions are removed, or when its sources come from a newer version.
    void aStageTemplateWithNothingToDrawFallsBack_data()
    {
        QTest::addColumn<QList<RegionSource>>("sources");
        QTest::newRow("no regions") << QList<RegionSource>{};
        QTest::newRow("only an unknown source") << QList<RegionSource>{RegionSource::Unknown};
    }
    void aStageTemplateWithNothingToDrawFallsBack()
    {
        QFETCH(QList<RegionSource>, sources);
        Template t;
        t.id = QUuid::createUuid();
        t.name = "Empty";
        t.kind = TemplateKind::Stage;
        for (RegionSource source : sources) {
            TextRegion r{QString::number(t.regions.size()), {}, RegionStyle{}, {}};
            r.source = source;
            t.regions << r;
        }
        const TemplateChoice choice = chooseStageTemplate(templateSet({t}), t.id.toString());
        QCOMPARE(choice.tmpl, builtInStageTemplate());
        QVERIFY2(choice.problem.contains("\"Empty\" has nothing this version can draw"), qPrintable(choice.problem));

        // One region it can draw is enough; the rest draw nothing.
        TextRegion clock{"clock", {}, RegionStyle{}, {}};
        clock.source = RegionSource::Clock;
        t.regions << clock;
        const TemplateChoice drawable = chooseStageTemplate(templateSet({t}), t.id.toString());
        QCOMPARE(drawable.tmpl, t);
        QVERIFY(drawable.problem.isEmpty());
    }

    // StageView draws the sources LiveState carries: Notes (#180), the look-ahead sources (#391), and
    // the slide images and audience mirror (#392). It draws fixed text from the template (#395).
    void aStageTemplateWithOneLiveSourceDraws_data()
    {
        QTest::addColumn<RegionSource>("source");
        QTest::newRow("notes") << RegionSource::Notes;
        QTest::newRow("next slide notes") << RegionSource::NextSlideNotes;
        QTest::newRow("next slide group") << RegionSource::NextSlideGroup;
        QTest::newRow("next arrangement group") << RegionSource::NextArrangementGroup;
        QTest::newRow("current slide image") << RegionSource::CurrentSlideImage;
        QTest::newRow("next slide image") << RegionSource::NextSlideImage;
        QTest::newRow("audience output") << RegionSource::AudienceOutput;
        QTest::newRow("fixed text") << RegionSource::FixedText;   // #395
        QTest::newRow("video time left") << RegionSource::VideoTimeLeft;   // #563
        QTest::newRow("item time") << RegionSource::ItemTime;   // #562
    }
    void aStageTemplateWithOneLiveSourceDraws()
    {
        QFETCH(RegionSource, source);
        Template t;
        t.id = QUuid::createUuid();
        t.name = "One box";
        t.kind = TemplateKind::Stage;
        TextRegion box{"box", "Box", RegionStyle{}, {}};
        box.source = source;
        t.regions << box;
        const TemplateChoice choice = chooseStageTemplate(templateSet({t}), t.id.toString());
        QCOMPARE(choice.tmpl, t);
        QVERIFY(choice.problem.isEmpty());
    }

    // #180: Backward-compatible extended RegionStyle fields, validation bounds, and unknown fill keys.
    void extendedRegionStyleBackwardCompatAndBounds()
    {
        // Legacy template JSON without any #180 keys loads identically to defaults with zero warnings.
        const QByteArray legacy = minimal({{"regions", QJsonArray{QJsonObject{
            {"id", "main"}, {"name", "Lyrics"}, {"color", "#ffffff"}, {"align", "center"}}}}});
        const TemplateJsonResult loaded = templateFromJson(legacy);
        QVERIFY2(loaded.tmpl && loaded.warnings.isEmpty(), qPrintable(loaded.error + loaded.warnings.join('\n')));
        const RegionStyle &s = loaded.tmpl->regions[0].style;
        QCOMPARE(s.italic, false);
        QCOMPARE(s.underline, false);
        QCOMPARE(s.strikeout, false);
        QCOMPARE(s.capitalization, Capitalization::None);
        QCOMPARE(s.fontCapitalization(), 0);
        QCOMPARE(s.letterSpacing, 0.0);
        QCOMPARE(s.opacity, 1.0);
        QCOMPARE(s.fill, BoxFill{});

        // Justify and Capitalization helpers map to Qt flags cleanly.
        RegionStyle j;
        j.hAlign = HAlign::Justify;
        QCOMPARE(j.horizontalAlignment(), int(Qt::AlignJustify));
        j.capitalization = Capitalization::AllCaps;
        QCOMPARE(j.fontCapitalization(), 1);
        j.capitalization = Capitalization::TitleCase;
        QCOMPARE(j.fontCapitalization(), 4);

        // Invalid values for new fields emit warnings and fall back to defaults.
        const QJsonObject badExt{
            {"id", "main"},
            {"italic", "yes"},
            {"underline", 1},
            {"strikeout", "nope"},
            {"capitalization", "shout"},
            {"letterSpacing", 0.9},
            {"opacity", -0.1},
            {"fill", QJsonObject{{"enabled", "on"}, {"color", "blue"}, {"opacity", 2.0}, {"radius", 0.5}, {"padding", 0.5}}},
        };
        const TemplateJsonResult badRes = templateFromJson(minimal({{"regions", QJsonArray{badExt}}}));
        QVERIFY2(badRes.tmpl, qPrintable(badRes.error));
        QCOMPARE(badRes.tmpl->regions[0].style, RegionStyle{});
        QCOMPARE(badRes.warnings.size(), 11);

        // Unknown keys inside fill survive save.
        QJsonObject o = object(templateToJson(sample()));
        QJsonArray regions = o["regions"].toArray();
        QJsonObject reg = regions[0].toObject();
        QJsonObject fill = reg["fill"].toObject();
        fill["futureBlur"] = 12;
        reg["fill"] = fill;
        regions[0] = reg;
        o["regions"] = regions;
        TemplateJsonResult kept = templateFromJson(json(o));
        QVERIFY2(kept.tmpl && kept.warnings.isEmpty(), qPrintable(kept.error + kept.warnings.join('\n')));
        const QJsonObject out = object(templateToJson(*kept.tmpl));
        QCOMPARE(out["regions"][0]["fill"]["futureBlur"].toInt(), 12);
    }

    void badValuesFallBackAndAreReported()
    {
        const QJsonObject bad{
            {"id", "main"},
            {"color", "red"},                                     // not hex
            {"maxSize", -1},
            {"weight", 1.5},
            {"align", "diagonal"},
            {"lineHeight", "tall"},
            {"frame", QJsonObject{{"x", 0.5}, {"w", 0.9}}},       // off the output
            {"shadow", "yes"},
            {"outline", QJsonObject{{"width", 4}}},
        };
        const TemplateJsonResult r = templateFromJson(minimal({
            {"kind", "banner"},
            {"safeArea", QJsonObject{{"x", 2}}},
            {"transitions", QJsonObject{{"content", QJsonObject{{"kind", "dissolve"}, {"ms", 500}}},
                                        {"background", QJsonObject{{"ms", -3}}}}},
            {"regions", QJsonArray{bad, QJsonObject{{"name", "no id"}}, QJsonObject{{"id", "main"}}, 7}},
        }));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        const Template &t = *r.tmpl;
        const RegionStyle defaults;
        QCOMPARE(t.kind, TemplateKind::Lyrics);
        QCOMPARE(t.safeAreaX, Template().safeAreaX);
        QCOMPARE(t.transitions.content.kind, TransitionKind::Cut);   // unknown kinds cut
        QCOMPARE(t.transitions.content.ms, 500);
        QCOMPARE(t.transitions.background.ms, Transitions().background.ms);
        QCOMPARE(t.regions.size(), 1);   // the one without an id, the duplicate, and the 7 are skipped
        QCOMPARE(t.regions[0].style, defaults);
        // One warning each: 8 region values (the frame counts once), kind, safe area, two transitions, 3 skipped.
        QCOMPARE(r.warnings.size(), 8 + 1 + 1 + 2 + 3);
        QVERIFY(r.warnings.join('\n').contains("region \"main\".color is \"red\""));
        QVERIFY(r.warnings.join('\n').contains("doesn't know; using a cut"));
    }

    void minSizeNeverExceedsMaxSize()
    {
        const TemplateJsonResult r = templateFromJson(minimal({
            {"regions", QJsonArray{QJsonObject{{"id", "main"}, {"maxSize", 0.05}, {"minSize", 0.08}}}}}));
        QVERIFY(r.tmpl);
        QCOMPARE(r.tmpl->regions[0].style.maxSize, 0.05);
        QCOMPARE(r.tmpl->regions[0].style.minSize, 0.05);
        QCOMPARE(r.warnings.size(), 1);
    }

    void malformedInputIsRefused_data()
    {
        QTest::addColumn<QByteArray>("input");
        QTest::newRow("not JSON") << QByteArray("{\"format\": ");
        QTest::newRow("a list") << QByteArray("[]");
        QTest::newRow("a song") << json({{"format", "visualis-song"}, {"version", 1}});
        QTest::newRow("no version") << json({{"format", "visualis-template"}});
        QTest::newRow("newer") << json({{"format", "visualis-template"}, {"version", 99}});
        QByteArray huge = minimal();
        huge.insert(1, QByteArray(templatelimits::kBytes, ' '));   // valid JSON, but too large
        QTest::newRow("oversized") << huge;
    }
    void malformedInputIsRefused()
    {
        QFETCH(QByteArray, input);
        const TemplateJsonResult r = templateFromJson(input);
        QVERIFY(!r.tmpl);
        QVERIFY(!r.error.isEmpty());
    }

    void tooManyRegionsKeepsTheFirst()
    {
        QJsonArray regions;
        for (int i = 0; i < templatelimits::kRegions + 5; ++i)
            regions.append(QJsonObject{{"id", QStringLiteral("r%1").arg(i)}});
        const TemplateJsonResult r = templateFromJson(minimal({{"regions", regions}}));
        QVERIFY(r.tmpl);
        QCOMPARE(r.tmpl->regions.size(), templatelimits::kRegions);
        QCOMPARE(r.tmpl->regions.last().id, QStringLiteral("r%1").arg(templatelimits::kRegions - 1));
        QCOMPARE(r.warnings.size(), 1);
    }

    void storeSavesLoadsListsAndRemoves()
    {
        TemplateStore store(*m_library);
        Template t = sample();
        QVERIFY(store.save(t).ok);
        QVERIFY(!t.id.isNull());
        QCOMPARE(t.revision, 1);
        QVERIFY(t.created.isValid());
        QStringList warnings;
        const std::optional<Template> loaded = store.load(t.id, &warnings);
        QVERIFY(loaded);
        QVERIFY(warnings.isEmpty());
        compareTemplates(*loaded, t);

        Template again = *loaded;
        again.name = "Another";
        QVERIFY(store.save(again).ok);
        QCOMPARE(again.revision, 2);
        QCOMPARE(again.created, t.created);

        Template b = sample();
        b.name = "aardvark";
        QVERIFY(store.save(b).ok);
        const QList<TemplateSummary> list = store.list();
        QCOMPARE(list.size(), 8);
        QCOMPARE(list[0].id, builtInLyricsTemplateId());   // built-ins first
        QVERIFY(list[0].builtIn);
        QCOMPARE(list[1].id, builtInScriptureTemplateId());
        QVERIFY(list[1].builtIn);
        QCOMPARE(list[2].id, builtInSideBySideScriptureTemplateId());
        QVERIFY(list[2].builtIn);
        QCOMPARE(list[3].id, builtInTitleTemplateId());
        QCOMPARE(list[3].kind, TemplateKind::Title);
        QVERIFY(list[3].builtIn);
        QCOMPARE(list[4].id, builtInLowerThirdTemplateId());
        QCOMPARE(list[4].kind, TemplateKind::LowerThird);
        QVERIFY(list[4].builtIn);
        QCOMPARE(list[5].id, builtInStageTemplateId());
        QVERIFY(list[5].builtIn);
        QCOMPARE(list[6].name, QStringLiteral("aardvark"));
        QCOMPARE(list[7].name, QStringLiteral("Another"));
        QCOMPARE(list[7].kind, TemplateKind::LowerThird);

        QVERIFY(store.remove(b.id).ok);
        QVERIFY(!store.remove(b.id).ok);
        QVERIFY(!store.load(b.id));
    }

    void builtInsCanOnlyBeRead()
    {
        TemplateStore store(*m_library);
        compareTemplates(*store.load(builtInLyricsTemplateId()), builtInLyricsTemplate());
        Template edited = builtInLyricsTemplate();
        edited.name = "Mine";
        QVERIFY(!store.save(edited).ok);
        QCOMPARE(edited.revision, builtInLyricsTemplate().revision);   // untouched
        QVERIFY(!store.remove(builtInLyricsTemplateId()).ok);
        QCOMPARE(store.load(builtInLyricsTemplateId())->name, QStringLiteral("Lyrics"));
        Template stage = builtInStageTemplate();
        stage.regions.clear();
        QVERIFY(!store.save(stage).ok);
        QVERIFY(!store.remove(builtInStageTemplateId()).ok);
        compareTemplates(*store.load(builtInStageTemplateId()), builtInStageTemplate());

        Template unnamed;
        QVERIFY(!store.save(unnamed).ok);
        QVERIFY(unnamed.id.isNull());   // a failed save leaves it as it was
    }

    // The outputs' fallback (#93) must work even if the template table can't be read.
    void builtInsSurviveAnUnreadableTable()
    {
        QSqlQuery q(m_library->database());
        QVERIFY(q.exec("DROP TABLE template"));
        TemplateStore store(*m_library);
        QCOMPARE(store.list().size(), builtInTemplates().size());
        QVERIFY(store.load(builtInLyricsTemplateId()));
        QVERIFY(store.load(builtInStageTemplateId()));
    }

    void aStoredTemplateWithBadValuesStillLoads()
    {
        const QUuid id = QUuid::createUuid();
        QSqlQuery q(m_library->database());
        q.prepare("INSERT INTO template (id, name, kind, body, created_at, updated_at) VALUES (?, 'T', 'lyrics', ?, '', '')");
        q.addBindValue(id.toString(QUuid::WithoutBraces));
        q.addBindValue(QString::fromUtf8(minimal({{"regions", QJsonArray{QJsonObject{{"id", "main"}, {"color", 5}}}}})));
        QVERIFY(q.exec());
        QStringList warnings;
        const std::optional<Template> t = TemplateStore(*m_library).load(id, &warnings);
        QVERIFY(t);
        QCOMPARE(t->id, id);
        QCOMPARE(warnings.size(), 1);
    }

    // A library from before templates gains them, and its songs keep everything.
    void anExistingLibraryMigrates()
    {
        QTemporaryDir dir;
        const auto &all = Library::migrations();
        const std::vector<Migration> v4(all.begin(), all.begin() + 4);   // before templates
        QCOMPARE(v4.back().version, 4);
        {
            auto old = Library::open(dir.path(), v4);
            QVERIFY2(old.library, qPrintable(old.message));
            QSqlQuery q(old.library->database());
            QVERIFY(q.exec("INSERT INTO song (id, title, created_at, updated_at) VALUES "
                           "('2d6c8a0e-0000-4000-8000-000000000001', 'Holy, Holy, Holy', "
                           "'2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')"));
            QVERIFY(q.exec("INSERT INTO song_group (id, song_id, position, label, color, slides) VALUES "
                           "('2d6c8a0e-0000-4000-8000-000000000002', '2d6c8a0e-0000-4000-8000-000000000001', "
                           "0, 'Verse 1', '', '[\"one\",\"two\"]')"));
        }
        auto now = Library::open(dir.path());
        QVERIFY2(now.library, qPrintable(now.message));
        QCOMPARE(now.library->schemaVersion(), Library::latestVersion());
        const std::optional<Song> song =
            SongStore(*now.library).load(QUuid::fromString(QStringLiteral("2d6c8a0e-0000-4000-8000-000000000001")));
        QVERIFY(song);
        QCOMPARE(song->title, QStringLiteral("Holy, Holy, Holy"));
        QVERIFY(song->defaultTemplate.isNull());
        QCOMPARE(song->groups.size(), 1);
        QCOMPARE(song->groups[0].slides, QStringList({"one", "two"}));
        QCOMPARE(song->groups[0].slideOverrides, QList<QJsonObject>({{}, {}}));

        TemplateStore templates(*now.library);
        QCOMPARE(templates.list().size(), builtInTemplates().size());   // only the built-ins
        Template t = sample();
        QVERIFY(templates.save(t).ok);
    }

    void slideOverridesAlwaysMatchTheSlides()
    {
        SongStore store(*m_library);
        const QJsonObject gold{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}};
        Song s;
        s.title = "Overrides";
        s.defaultTemplate = QUuid::createUuid();
        s.groups = {Group{{}, "Short", {}, {"a", "b", "c"}}, Group{{}, "Long", {}, {"d"}}, Group{{}, "None", {}, {"e", "f"}}};
        s.groups[0].slideOverrides = {gold};                       // fewer than the slides: padded
        s.groups[1].slideOverrides = {gold, gold, gold};           // more: trimmed
        QVERIFY(store.save(s).ok);
        const std::optional<Song> loaded = store.load(s.id);
        QVERIFY(loaded);
        for (const Group &g : loaded->groups)
            QCOMPARE(g.slideOverrides.size(), g.slides.size());
        QCOMPARE(loaded->groups[0].slideOverrides, QList<QJsonObject>({gold, {}, {}}));
        QCOMPARE(loaded->groups[1].slideOverrides, QList<QJsonObject>({gold}));
        QCOMPARE(loaded->groups[2].slideOverrides, QList<QJsonObject>({{}, {}}));
        QCOMPARE(loaded->defaultTemplate, s.defaultTemplate);
        QCOMPARE(*loaded, s);   // the caller's song got the same fitting

        // Removing a slide and saving again keeps them in step.
        Song edited = *loaded;
        edited.groups[0].slides.removeLast();
        QVERIFY(store.save(edited).ok);
        QCOMPARE(store.load(s.id)->groups[0].slideOverrides.size(), 2);
    }

    void songJsonCarriesOverridesOnlyWhenThereAreSome()
    {
        Song s;
        s.title = "Plain";
        s.groups = {Group{QUuid::createUuid(), "Verse", {}, {"a", "b"}}};
        const QJsonObject plain = object(songToJson(s));
        QVERIFY(!plain.contains("defaultTemplate"));
        QVERIFY(!plain["groups"][0].toObject().contains("slideOverrides"));   // files look as they did

        const QJsonObject gold{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}};
        s.defaultTemplate = QUuid::createUuid();
        s.groups[0].slideOverrides = {{}, gold};
        const SongJsonResult r = songFromJson(songToJson(s));
        QVERIFY2(r.song, qPrintable(r.error));
        QCOMPARE(r.song->defaultTemplate, s.defaultTemplate);
        QCOMPARE(r.song->groups[0].slideOverrides, s.groups[0].slideOverrides);
    }

    void anOverrideWinsAndTheRestFollowsTheTemplate()
    {
        Template t = builtInLyricsTemplate();
        const QJsonObject item{{"regions", QJsonObject{{"main", QJsonObject{
            {"color", "#ffcc00"}, {"shadow", QJsonObject{{"opacity", 0.3}}}}}}}};
        RegionStyle s = *effectiveStyle(t, "main", item);
        QCOMPARE(s.color, QStringLiteral("#ffcc00"));
        QCOMPARE(s.shadow.opacity, 0.3);
        QCOMPARE(s.shadow.color, t.regions[0].style.shadow.color);
        QCOMPARE(s.fontFamily, t.regions[0].style.fontFamily);

        // Change the template: every property that isn't overridden follows it.
        RegionStyle &base = t.regions[0].style;
        base.color = "#00ff00";
        base.fontFamily = "Avenir Next";
        base.maxSize = 0.07;
        base.shadow.opacity = 0.9;
        base.shadow.color = "#202020";
        base.frame = QRectF(0.1, 0.5, 0.8, 0.4);
        s = *effectiveStyle(t, "main", item);
        RegionStyle expected = base;
        expected.color = "#ffcc00";
        expected.shadow.opacity = 0.3;
        QCOMPARE(s, expected);

        // No overrides is the template itself.
        QCOMPARE(*effectiveStyle(t, "main", QJsonObject()), base);
    }

    void theSlideBeatsTheItem()
    {
        const Template t = builtInLyricsTemplate();
        const QJsonObject item{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}, {"weight", 800}}}}}};
        const QJsonObject slide{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ff0000"}}}}}};
        const RegionStyle s = *effectiveStyle(t, "main", QList<QJsonObject>{item, slide});
        QCOMPARE(s.color, QStringLiteral("#ff0000"));
        QCOMPARE(s.weight, 800);
    }

    void aBadOverrideShowsTheTemplate()
    {
        const Template t = builtInLyricsTemplate();
        QStringList warnings;
        const QJsonObject o{{"regions", QJsonObject{{"main", QJsonObject{{"color", "gold"}, {"frame", QJsonObject{{"y", 0.6}}}}}}}};
        const RegionStyle s = *effectiveStyle(t, "main", o, &warnings);
        QCOMPARE(s, t.regions[0].style);   // y 0.6 with h 0.84 runs off the output
        QCOMPARE(warnings.size(), 2);

        warnings.clear();
        QCOMPARE(*effectiveStyle(t, "main", QJsonObject{{"regions", 3}}, &warnings), t.regions[0].style);
        QCOMPARE(warnings.size(), 1);
        QVERIFY(!effectiveStyle(t, "nope", QJsonObject()));
    }

    void anOverrideCanPickTheTemplate()
    {
        const QUuid id = QUuid::createUuid();
        QCOMPARE(overrideTemplateId({{"template", id.toString(QUuid::WithoutBraces)}}), id);
        QVERIFY(overrideTemplateId({}).isNull());
        QVERIFY(overrideTemplateId({{"template", 4}}).isNull());
    }

    // Codex on #102 (1): what's saved must load back with the same regions.
    void saveRefusesWhatTheReaderWouldChange_data()
    {
        QTest::addColumn<QStringList>("ids");
        QTest::addColumn<QString>("color");
        QTest::newRow("spaces around an id") << QStringList{" main "} << "#ffffff";
        QTest::newRow("the same id once trimmed") << QStringList{"main", "main\t"} << "#ffffff";
        QTest::newRow("an id over the limit") << QStringList{QString(templatelimits::kTextLength + 1, 'x')} << "#ffffff";
        QTest::newRow("a value the reader replaces") << QStringList{"main"} << "white";
    }
    void saveRefusesWhatTheReaderWouldChange()
    {
        QFETCH(QStringList, ids);
        QFETCH(QString, color);
        Template t;
        t.name = "Odd";
        for (const QString &id : ids) {
            RegionStyle style;
            style.color = color;
            t.regions << TextRegion{id, {}, style, {}};
        }
        const Template before = t;
        TemplateStore store(*m_library);
        const TemplateStore::Result r = store.save(t);
        QVERIFY(!r.ok);
        QVERIFY(!r.error.isEmpty());
        QCOMPARE(t, before);
        QCOMPARE(store.list().size(), builtInTemplates().size());   // only the built-ins
    }

    // Codex on #102 (4).
    void aRevisionAtTheLimitIsRefusedNotOverflowed()
    {
        Template t = sample();
        t.revision = std::numeric_limits<int>::max();
        QVERIFY(!TemplateStore(*m_library).save(t).ok);
        QCOMPARE(t.revision, std::numeric_limits<int>::max());
        t.revision = -1;
        QVERIFY(!TemplateStore(*m_library).save(t).ok);
    }

    // Codex on #102 (2): rules between properties hold for the final style, not each layer.
    void layersAreCheckedTogether()
    {
        const Template t = builtInLyricsTemplate();
        const RegionStyle &base = t.regions[0].style;
        auto layer = [](const QJsonObject &main) { return QJsonObject{{"regions", QJsonObject{{"main", main}}}}; };
        QStringList warnings;

        // Alone, the item's maxSize is below the template's minSize; the slide's isn't.
        RegionStyle s = *effectiveStyle(t, "main", {layer({{"maxSize", 0.02}}), layer({{"maxSize", 0.08}})}, &warnings);
        QCOMPARE(s.maxSize, 0.08);
        QCOMPARE(s.minSize, base.minSize);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));

        // A frame moved down by the item and shortened by the slide fits once both apply.
        s = *effectiveStyle(t, "main", {layer({{"frame", QJsonObject{{"y", 0.6}}}}), layer({{"frame", QJsonObject{{"h", 0.3}}}})}, &warnings);
        QCOMPARE(s.frame, QRectF(base.frame.x(), 0.6, base.frame.width(), 0.3));
        QVERIFY(warnings.isEmpty());

        // The final style still obeys them.
        s = *effectiveStyle(t, "main", layer({{"maxSize", 0.02}}), &warnings);
        QCOMPARE(s.minSize, 0.02);
        QCOMPARE(warnings.size(), 1);
    }

    // Codex (3) and claude-3 (b) on #102: one form of "no overrides", at every boundary.
    void slideOverridesFitAtTheJsonBoundaries()
    {
        const QJsonObject gold{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}};
        Song s;
        s.title = "Fitting";
        s.groups = {Group{QUuid::createUuid(), "Short", {}, {"a", "b", "c"}}, Group{QUuid::createUuid(), "Long", {}, {"d"}},
                    Group{QUuid::createUuid(), "Empty", {}, {"e"}}};
        s.groups[0].slideOverrides = {gold};
        s.groups[1].slideOverrides = {gold, gold, gold};
        s.groups[2].slideOverrides = {{}, {}};   // all empty: written as none

        const QJsonObject written = object(songToJson(s));
        QCOMPARE(written["groups"][0]["slideOverrides"].toArray().size(), 3);
        QCOMPARE(written["groups"][1]["slideOverrides"].toArray().size(), 1);
        QVERIFY(!written["groups"][2].toObject().contains("slideOverrides"));

        const SongJsonResult r = songFromJson(songToJson(s));
        QVERIFY2(r.song, qPrintable(r.error));
        for (const Group &g : r.song->groups)
            QCOMPARE(g.slideOverrides.size(), g.slides.size());
        QCOMPARE(r.song->groups[0].slideOverrides, QList<QJsonObject>({gold, {}, {}}));
        QCOMPARE(r.song->groups[1].slideOverrides, QList<QJsonObject>({gold}));

        // A song from the library equals the same song from its export, and from before saving.
        SongStore store(*m_library);
        Song plain = s;
        for (Group &g : plain.groups)
            g.slideOverrides.clear();
        Song saved = plain;
        QVERIFY(store.save(saved).ok);
        const Song loaded = *store.load(saved.id);
        QCOMPARE(*songFromJson(songToJson(loaded)).song, loaded);
        plain.id = saved.id;
        plain.created = saved.created;
        plain.updated = saved.updated;
        QCOMPARE(loaded, plain);
    }

    // PR #123 review: an oversized override already in a library is kept as stored, and
    // never lost to a write of something else. Nothing writes a new one. A file's is dropped
    // on import, with a warning.
    void anOversizedStoredOverrideSurvivesOtherWrites()
    {
        SongStore store(*m_library);
        const QJsonObject gold{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}};
        const QJsonObject big{{"later", QString(20 * 1024, 'x')}};
        Song s;
        s.title = "Big";
        s.groups = {Group{{}, "Verse", {}, {"a", "b", "c"}}};
        QVERIFY(store.save(s).ok);
        storeOverridesRaw(s.groups[0].id, QJsonArray{gold, big, QJsonObject{}});
        const QString stored = storedOverridesRaw(s.groups[0].id);

        Song loaded = *store.load(s.id);
        QCOMPARE(loaded.groups[0].slideOverrides[1], big);   // as stored; rendering leaves it out
        loaded.title = "Big, renamed";
        QVERIFY2(store.save(loaded).ok, "a title save");
        QCOMPARE(storedOverridesRaw(s.groups[0].id), stored);
        loaded.groups[0].slideOverrides[2] = gold;   // another slide's style
        const SongStore::Result r = store.saveSlideOverrides(loaded);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(store.load(s.id)->groups[0].slideOverrides, (QList<QJsonObject>{gold, big, gold}));

        Song bigger = loaded;   // a new oversized one is refused
        bigger.groups[0].slideOverrides[0] = QJsonObject{{"later", QString(20 * 1024, 'y')}};
        QVERIFY(!store.save(bigger).ok);
        QVERIFY(!store.saveSlideOverrides(bigger).ok);

        Song imported = s;
        imported.groups[0].slideOverrides = {gold, big, {}};
        const SongJsonResult r2 = songFromJson(songToJson(imported));
        QVERIFY2(r2.song, qPrintable(r2.error));
        QCOMPARE(r2.song->groups[0].slideOverrides, (QList<QJsonObject>{gold, {}, {}}));
        QCOMPARE(r2.warnings.size(), 1);
    }

    // Codex on #102 (5): unusable overrides are reported, at import too.
    void malformedSlideOverridesAreReported()
    {
        QJsonObject song{{"format", "visualis-song"}, {"version", 1}, {"title", "Malformed"},
                         {"groups", QJsonArray{
                             QJsonObject{{"label", "Verse"}, {"slides", QJsonArray{"a"}}, {"slideOverrides", 42}},
                             QJsonObject{{"label", "Chorus"}, {"slides", QJsonArray{"b", "c"}}, {"slideOverrides", QJsonArray{42, QJsonObject{}}}},
                             QJsonObject{{"label", "Tag"}, {"slides", QJsonArray{"d"}}, {"slideOverrides", QJsonArray{QJsonObject{}, QJsonObject{}}}},
                         }}};
        const SongJsonResult r = songFromJson(json(song));
        QVERIFY2(r.song, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 3);
        QVERIFY(r.warnings[0].contains("Verse"));
        QVERIFY(r.warnings[1].contains("slide 1"));
        QVERIFY(r.warnings[2].contains("2 slide overrides for 1 slides"));
        for (const Group &g : r.song->groups)
            QCOMPARE(g.slideOverrides.size(), g.slides.size());

        QTemporaryDir folder;
        QFile f(folder.filePath("Malformed.visualis-song.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(json(song));
        f.close();
        SongStore store(*m_library);
        const SongImportReport report = importSongs(folder.path(), store);
        QCOMPARE(report.imported, QStringList{"Malformed"});
        QCOMPARE(report.warnings.size(), 3);
        QVERIFY(report.warnings[0].startsWith("Malformed.visualis-song.json: "));
    }

    // claude-3 on #102 (a): an editor save keeps the overrides of slides it didn't change.
    void editingLyricsKeepsSlideOverrides()
    {
        const QJsonObject gold{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}};
        Song s;
        s.title = "Edited";
        s.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {"one", "two"}}, Group{QUuid::createUuid(), "Chorus", {}, {"sing"}}};
        s.groups[0].slideOverrides = {{}, gold};
        s.groups[1].slideOverrides = {gold};

        // Unchanged text keeps everything.
        LyricsEdit same = applyLyricsText(s, lyricsText(s), builtInGroups());
        QCOMPARE(same.song.groups[0].slideOverrides, s.groups[0].slideOverrides);
        QCOMPARE(same.song.groups[1].slideOverrides, s.groups[1].slideOverrides);
        QVERIFY(same.warnings.isEmpty());

        // Editing the chorus's one slide keeps both groups' (#95: it follows by position).
        const LyricsEdit edited = applyLyricsText(s, "[Verse 1]\none\n\ntwo\n\n[Chorus]\nsing it", builtInGroups());
        QCOMPARE(edited.song.groups[0].slideOverrides, s.groups[0].slideOverrides);
        QCOMPARE(edited.song.groups[1].slideOverrides, s.groups[1].slideOverrides);
        QVERIFY(edited.warnings.isEmpty());
    }

    // Codex's second pass on #102 (2): the caller gets the template as it loads back.
    void saveReturnsTheTemplateAsItLoads()
    {
        TemplateStore store(*m_library);
        Template t = sample();
        t.name = "  Spaced name  ";
        t.regions[0].name = " Title ";
        t.regions[0].style.fontFamily = " Avenir Next\t";
        t.regions[0].style.color = "#80FFCC00";
        t.regions[0].style.shadow.color = "#ABCDEF";
        QVERIFY(store.save(t).ok);
        QCOMPARE(t.name, QStringLiteral("Spaced name"));
        QCOMPARE(t.regions[0].name, QStringLiteral("Title"));
        QCOMPARE(t.regions[0].style.fontFamily, QStringLiteral("Avenir Next"));
        QCOMPARE(t.regions[0].style.color, QStringLiteral("#80ffcc00"));
        QCOMPARE(t.regions[0].style.shadow.color, QStringLiteral("#abcdef"));
        compareTemplates(*store.load(t.id), t);
        QCOMPARE(store.list().last().name, QStringLiteral("Spaced name"));
    }

    // Codex's second pass on #102 (1): the parser tidies slides it reads, so a group the
    // operator didn't touch must still count as unchanged and keep its slides as they were.
    void untouchedSlidesKeepTheirTextAndOverrides()
    {
        const QJsonObject gold{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}};
        Song s;
        s.title = "Untidy";
        s.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {" one ", "two\t\nthree", QStringLiteral("four ")}},
                    Group{QUuid::createUuid(), "Chorus", {}, {"sing"}}};
        s.groups[0].slideOverrides = {gold, {}, gold};

        const LyricsEdit same = applyLyricsText(s, lyricsText(s), builtInGroups());
        QCOMPARE(same.song.groups[0].slides, s.groups[0].slides);
        QCOMPARE(same.song.groups[0].slideOverrides, s.groups[0].slideOverrides);
        QVERIFY2(same.warnings.isEmpty(), qPrintable(same.warnings.join('\n')));

        // Editing another group leaves this one alone too.
        QString text = lyricsText(s);
        text.replace("[Chorus]\nsing", "[Chorus]\nsing it");
        const LyricsEdit other = applyLyricsText(s, text, builtInGroups());
        QCOMPARE(other.song.groups[0].slides, s.groups[0].slides);
        QCOMPARE(other.song.groups[0].slideOverrides, s.groups[0].slideOverrides);
        QVERIFY(other.warnings.isEmpty());
    }

    // #122 review: the template editor saves from the GUI thread while the service runs, so
    // another program holding the write lock makes a save fail at once with `busy` instead of
    // freezing the operator window and the outputs for the busy timeout.
    void aSaveWhileAnotherProgramWritesIsBusyAtOnce()
    {
        TemplateStore store(*m_library);
        Template kept = sample();
        QVERIFY(store.save(kept).ok);
        {
            OtherProgram other(m_library->folder());
            QVERIFY(other.holdWriteLock());

            QElapsedTimer t;
            t.start();
            Template edited = kept;
            edited.name = "Edited";
            const TemplateStore::Result saved = store.save(edited);
            const TemplateStore::Result removed = store.remove(kept.id);
            QVERIFY(!saved.ok && saved.busy);
            QVERIFY(!removed.ok && removed.busy);
            QCOMPARE(edited.name, QStringLiteral("Edited"));   // left as it was
            QCOMPARE(edited.revision, kept.revision);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());

            QVERIFY(other.releaseLock());
        }
        Template edited = kept;
        QVERIFY(store.save(edited).ok);
        QVERIFY(store.remove(kept.id).ok);
    }

    // #94: dragging a frame in the editor keeps it on the output and no smaller than the minimum.
    void draggingAFrameStaysOnTheOutput_data()
    {
        QTest::addColumn<int>("edges");
        QTest::addColumn<QPointF>("delta");
        QTest::addColumn<QRectF>("expected");
        const int all = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;
        // From (0.1, 0.2, 0.5, 0.4): right edge 0.6, bottom 0.6.
        QTest::newRow("move") << all << QPointF(0.1, -0.1) << QRectF(0.2, 0.1, 0.5, 0.4);
        QTest::newRow("move past the right and bottom stops at the edge") << all << QPointF(0.9, 0.9) << QRectF(0.5, 0.6, 0.5, 0.4);
        QTest::newRow("move past the left and top stops at the edge") << all << QPointF(-1, -1) << QRectF(0, 0, 0.5, 0.4);
        QTest::newRow("right edge grows") << int(Qt::RightEdge) << QPointF(0.2, 0.5) << QRectF(0.1, 0.2, 0.7, 0.4);
        QTest::newRow("right edge stops at the output") << int(Qt::RightEdge) << QPointF(2, 0) << QRectF(0.1, 0.2, 0.9, 0.4);
        QTest::newRow("left edge past 0 shrinks nothing on the right") << int(Qt::LeftEdge) << QPointF(-0.5, 0) << QRectF(0, 0.2, 0.6, 0.4);
        QTest::newRow("left edge stops at the minimum width") << int(Qt::LeftEdge) << QPointF(0.9, 0) << QRectF(0.6 - kMinFrameSize, 0.2, kMinFrameSize, 0.4);
        QTest::newRow("top-left corner") << int(Qt::LeftEdge | Qt::TopEdge) << QPointF(-0.05, -0.1) << QRectF(0.05, 0.1, 0.55, 0.5);
        QTest::newRow("bottom edge stops at the minimum height") << int(Qt::BottomEdge) << QPointF(0, -1) << QRectF(0.1, 0.2, 0.5, kMinFrameSize);
    }

    void draggingAFrameStaysOnTheOutput()
    {
        QFETCH(int, edges);
        QFETCH(QPointF, delta);
        QFETCH(QRectF, expected);
        const QRectF r = draggedFrame(QRectF(0.1, 0.2, 0.5, 0.4), Qt::Edges(edges), delta);
        QVERIFY2(qAbs(r.x() - expected.x()) < 1e-9 && qAbs(r.y() - expected.y()) < 1e-9
                     && qAbs(r.width() - expected.width()) < 1e-9 && qAbs(r.height() - expected.height()) < 1e-9,
                 qPrintable(QStringLiteral("got %1 %2 %3 %4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height())));
    }

    // #178: Photoshop-style magnetic center snapping when moving or resizing near 0.50.
    void snappedDraggedFrameSnapsToCenters()
    {
        constexpr Qt::Edges kAll = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;
        // Start (0.1, 0.2, 0.4, 0.2): center at (0.3, 0.3). Move to center (0.495, 0.505) -> snaps to (0.5, 0.5).
        const SnappedFrame both = snappedDraggedFrame(QRectF(0.1, 0.2, 0.4, 0.2), kAll, QPointF(0.195, 0.205));
        QVERIFY(both.snapX);
        QVERIFY(both.snapY);
        QVERIFY(qAbs(both.frame.center().x() - 0.5) < 1e-9);
        QVERIFY(qAbs(both.frame.center().y() - 0.5) < 1e-9);
        QCOMPARE(both.frame.width(), 0.4);
        QCOMPARE(both.frame.height(), 0.2);

        // Moving slightly outside the soft threshold (1% away) moves freely without trapping.
        const SnappedFrame miss = snappedDraggedFrame(QRectF(0.1, 0.2, 0.4, 0.2), kAll, QPointF(0.19, 0.21));
        QVERIFY(!miss.snapX);
        QVERIFY(!miss.snapY);
        QVERIFY(qAbs(miss.frame.x() - 0.29) < 1e-9);
        QVERIFY(qAbs(miss.frame.y() - 0.41) < 1e-9);

        // Passing threshold 0 (Alt/Option held) bypasses snap even when right next to center.
        const SnappedFrame bypassed = snappedDraggedFrame(QRectF(0.1, 0.2, 0.4, 0.2), kAll, QPointF(0.195, 0.205), 0.0);
        QVERIFY(!bypassed.snapX);
        QVERIFY(!bypassed.snapY);
        QVERIFY(qAbs(bypassed.frame.x() - 0.295) < 1e-9);

        // Independent X/Y thresholds allow aspect-aware snapping (e.g. wider Y threshold on 16:9).
        const SnappedFrame splitThresh = snappedDraggedFrame(
            QRectF(0.1, 0.2, 0.4, 0.2), kAll, QPointF(0.19, 0.21), 0.005, 0.012);
        QVERIFY(!splitThresh.snapX);
        QVERIFY(splitThresh.snapY);
        QVERIFY(qAbs(splitThresh.frame.x() - 0.29) < 1e-9);
        QVERIFY(qAbs(splitThresh.frame.center().y() - 0.5) < 1e-9);

        // Resizing the right edge so the box becomes horizontally centered engages snapX.
        const SnappedFrame resizeX = snappedDraggedFrame(QRectF(0.2, 0.2, 0.4, 0.2), Qt::RightEdge, QPointF(0.19, 0.0));
        QVERIFY(resizeX.snapX);
        QVERIFY(!resizeX.snapY);
        QVERIFY(qAbs(resizeX.frame.center().x() - 0.5) < 1e-9);
        QVERIFY(qAbs(resizeX.frame.left() - 0.2) < 1e-9);
        QVERIFY(qAbs(resizeX.frame.right() - 0.8) < 1e-9);

        // Resizing left / top / bottom edges near center snaps each axis; impossible center snap is skipped.
        const SnappedFrame resizeLeft = snappedDraggedFrame(QRectF(0.4, 0.2, 0.4, 0.2), Qt::LeftEdge, QPointF(-0.19, 0.0));
        QVERIFY(resizeLeft.snapX && qAbs(resizeLeft.frame.left() - 0.2) < 1e-9);
        const SnappedFrame resizeBottom = snappedDraggedFrame(QRectF(0.2, 0.2, 0.4, 0.3), Qt::BottomEdge, QPointF(0.0, 0.29));
        QVERIFY(resizeBottom.snapY && qAbs(resizeBottom.frame.bottom() - 0.8) < 1e-9);
        const SnappedFrame impossible = snappedDraggedFrame(QRectF(0.6, 0.2, 0.2, 0.2), Qt::RightEdge, QPointF(0.05, 0.0));
        QVERIFY(!impossible.snapX);
    }

    // #200: a drag as both editors' canvases send it, so the Theme and Edit canvases agree.
    void canvasDraggedFrameTakesTheCanvasInput()
    {
        constexpr Qt::Edges kAll = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;
        const QRectF start(0.1, 0.1, 0.4, 0.3);   // centre (0.3, 0.25)
        // Rounded to 4 places: 0.1 + 0.19731 is 0.29731, not float noise.
        const auto free = canvasDraggedFrame(start, kAll, {0.19731, 0.0}, false, 0.005, 0.005);
        QVERIFY(free);
        QCOMPARE(free->frame.x(), 0.2973);
        QVERIFY(!free->snapX);
        // Snap uses each axis's threshold; a negative Y one takes X's, a negative X one the default.
        const auto snapped = canvasDraggedFrame(start, kAll, {0.197, 0.247}, true, 0.005, -1);
        QVERIFY(snapped && snapped->snapX && snapped->snapY);
        QCOMPARE(snapped->frame, QRectF(0.3, 0.35, 0.4, 0.3));
        const auto byDefault = canvasDraggedFrame(start, kAll, {0.2 - kCenterSnapThreshold / 2, 0}, true, -1, -1);
        QVERIFY(byDefault && byDefault->snapX);
        const auto tight = canvasDraggedFrame(start, kAll, {0.197, 0}, true, 0.001, 0.001);
        QVERIFY(tight && !tight->snapX);
        // Not a drag at all.
        QVERIFY(!canvasDraggedFrame(start, kAll, {qQNaN(), 0}, true, 0.005, 0.005));
        QVERIFY(!canvasDraggedFrame(QRectF(qInf(), 0, 0.4, 0.3), kAll, {0, 0}, true, 0.005, 0.005));
    }

    // With the aspect ratio locked, a resize scales the box by one factor on both axes (#400).
    // Dragging a corner scales by the side that moved more, with the opposite corner fixed. Dragging
    // a side scales with the opposite side fixed, and the other axis grows equally on both sides of
    // the box's center.
    void aLockedResizeKeepsTheAspectRatio_data()
    {
        QTest::addColumn<QRectF>("start");
        QTest::addColumn<int>("edges");
        QTest::addColumn<QPointF>("delta");
        QTest::addColumn<QRectF>("expected");
        const QRectF box(0.2, 0.2, 0.4, 0.2);   // twice as wide as high, in fractions
        QTest::newRow("bottom-right, x moved more") << box << int(Qt::RightEdge | Qt::BottomEdge)
                                                    << QPointF(0.1, 0.02) << QRectF(0.2, 0.2, 0.5, 0.25);
        QTest::newRow("top-left, y moved more") << box << int(Qt::LeftEdge | Qt::TopEdge)
                                                << QPointF(-0.02, -0.1) << QRectF(0.0, 0.1, 0.6, 0.3);
        QTest::newRow("right side") << box << int(Qt::RightEdge) << QPointF(0.2, 0.0)
                                    << QRectF(0.2, 0.15, 0.6, 0.3);
        QTest::newRow("bottom side") << box << int(Qt::BottomEdge) << QPointF(0.0, -0.1)
                                     << QRectF(0.3, 0.2, 0.2, 0.1);
        // Scaling stops when the first side reaches the output's edge.
        QTest::newRow("stops at the bottom") << QRectF(0.1, 0.7, 0.4, 0.2) << int(Qt::RightEdge | Qt::BottomEdge)
                                             << QPointF(0.3, 0.0) << QRectF(0.1, 0.7, 0.6, 0.3);
        // It also stops when the shorter side reaches kMinFrameSize.
        QTest::newRow("stops at the smallest") << box << int(Qt::RightEdge | Qt::BottomEdge)
                                               << QPointF(-0.5, 0.0) << QRectF(0.2, 0.2, 0.1, 0.05);
        // Dragging all four edges moves the box without scaling it.
        QTest::newRow("move") << box << int(Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge)
                              << QPointF(0.1, 0.1) << QRectF(0.3, 0.3, 0.4, 0.2);
    }
    void aLockedResizeKeepsTheAspectRatio()
    {
        QFETCH(QRectF, start);
        QFETCH(int, edges);
        QFETCH(QPointF, delta);
        QFETCH(QRectF, expected);
        const auto res = canvasDraggedFrame(start, Qt::Edges(edges), delta, false, -1, -1, true);
        QVERIFY(res);
        QCOMPARE(res->frame, expected);
    }

    // A locked resize doesn't snap to the center, because snapping would change the aspect ratio.
    void aLockedResizeDoesntSnap()
    {
        const QRectF box(0.2, 0.2, 0.4, 0.2);
        const auto unlocked = canvasDraggedFrame(box, Qt::RightEdge, {0.198, 0}, true, 0.005, 0.005);
        QVERIFY(unlocked && unlocked->snapX);
        const auto locked = canvasDraggedFrame(box, Qt::RightEdge, {0.198, 0}, true, 0.005, 0.005, true);
        QVERIFY(locked && !locked->snapX && !locked->snapY);
        QCOMPARE(locked->frame, QRectF(0.2, 0.1505, 0.598, 0.299));
    }

    // Resizing a turned box by any handle keeps the opposite corner, or the middle of the opposite side,
    // where it is on the output (#401).
    void resizingATurnedBoxHoldsTheOppositeSide_data()
    {
        QTest::addColumn<double>("rotation");
        QTest::addColumn<double>("aspect");
        QTest::addColumn<int>("edges");
        QTest::addColumn<bool>("keepAspect");
        const QList<std::pair<const char *, Qt::Edges>> handles = {
            {"nw", Qt::LeftEdge | Qt::TopEdge}, {"n", Qt::TopEdge}, {"ne", Qt::RightEdge | Qt::TopEdge},
            {"e", Qt::RightEdge}, {"se", Qt::RightEdge | Qt::BottomEdge}, {"s", Qt::BottomEdge},
            {"sw", Qt::LeftEdge | Qt::BottomEdge}, {"w", Qt::LeftEdge}};
        for (const double aspect : {16.0 / 9.0, 4.0 / 3.0}) {
            for (const double rotation : {30.0, 90.0, -45.0, 180.0}) {
                for (const auto &[name, edges] : handles) {
                    for (const bool keep : {false, true}) {
                        QTest::addRow("%s at %g on %.2f%s", name, rotation, aspect, keep ? ", locked" : "")
                            << rotation << aspect << int(edges) << keep;
                    }
                }
            }
        }
    }
    void resizingATurnedBoxHoldsTheOppositeSide()
    {
        QFETCH(double, rotation);
        QFETCH(double, aspect);
        QFETCH(int, edges);
        QFETCH(bool, keepAspect);
        // Returns where a point of the box is drawn, in units of the output's height. The point is given as a
        // fraction of the box's frame.
        const auto drawnAt = [&](const QRectF &f, double fx, double fy) {
            const double r = std::hypot((fx - 0.5) * f.width() * aspect, (fy - 0.5) * f.height());
            const double angle = std::atan2((fy - 0.5) * f.height(), (fx - 0.5) * f.width() * aspect) + qDegreesToRadians(rotation);
            return QPointF(f.center().x() * aspect + r * std::cos(angle), f.center().y() + r * std::sin(angle));
        };
        const auto opposite = [&](Qt::Edge startEdge, Qt::Edge endEdge) {
            return edges & startEdge ? 1.0 : edges & endEdge ? 0.0 : 0.5;
        };
        const double hx = opposite(Qt::LeftEdge, Qt::RightEdge), hy = opposite(Qt::TopEdge, Qt::BottomEdge);
        const QRectF start(0.3, 0.4, 0.4, 0.2);
        for (const QPointF delta : {QPointF(0.05, 0.03), QPointF(-0.06, 0.02), QPointF(0.9, -0.9), QPointF(-0.9, 0.9)}) {
            const auto res = canvasDraggedFrame(start, Qt::Edges(edges), delta, true, -1, -1, keepAspect, {rotation, aspect});
            QVERIFY(res);
            QVERIFY(!res->snapX && !res->snapY);
            const QRectF f = res->frame;
            QVERIFY(frameAllowed(f, rotation));
            QVERIFY(f.width() >= kMinFrameSize && f.height() >= kMinFrameSize);
            const QPointF drift = drawnAt(f, hx, hy) - drawnAt(start, hx, hy);
            QVERIFY2(std::hypot(drift.x(), drift.y()) < 0.0005, qPrintable(QStringLiteral("drifted %1, %2").arg(drift.x()).arg(drift.y())));
            if (keepAspect)
                QVERIFY(qAbs(f.width() / f.height() - 2.0) < 0.01);
        }
    }

    // A turned box whose center is on the output's edge can still grow along that edge. The rotation's
    // rounding error must not count as the center leaving the output (#401).
    void aTurnedBoxOnTheEdgeResizesAlongIt_data()
    {
        QTest::addColumn<QPointF>("center");
        QTest::addColumn<double>("rotation");
        const QList<std::pair<const char *, QPointF>> centers = {
            {"left", {0, 0.5}}, {"right", {1, 0.5}}, {"top", {0.5, 0}}, {"bottom", {0.5, 1}}};
        for (const auto &[name, center] : centers) {
            for (const double rotation : {90.0, -90.0, 180.0})
                QTest::addRow("%s at %g", name, rotation) << center << rotation;
        }
    }
    void aTurnedBoxOnTheEdgeResizesAlongIt()
    {
        QFETCH(QPointF, center);
        QFETCH(double, rotation);
        const QRectF start(center.x() - 0.2, center.y() - 0.1, 0.4, 0.2);
        const bool sideEdge = center.y() == 0.5;
        const bool quarterTurn = qAbs(rotation) == 90;
        // Along a side edge the pointer moves up and down. At 90 degrees, that drags the frame's left or
        // right side.
        const bool pullsWidth = sideEdge == quarterTurn;
        for (const Qt::Edge edge : pullsWidth ? QList{Qt::LeftEdge, Qt::RightEdge} : QList{Qt::TopEdge, Qt::BottomEdge}) {
            int grew = 0;
            for (const double by : {-0.1, 0.1}) {
                const QPointF delta = sideEdge ? QPointF(0, by) : QPointF(by, 0);
                const auto res = canvasDraggedFrame(start, edge, delta, false, -1, -1, false, {rotation, 16.0 / 9.0});
                QVERIFY(res);
                const double change = pullsWidth ? res->frame.width() - 0.4 : res->frame.height() - 0.2;
                QVERIFY2(qAbs(change) > 0.04, qPrintable(QString::number(change)));   // one way grows, the other shrinks
                grew += change > 0;
                const QPointF now = res->frame.center();
                QVERIFY(qAbs(sideEdge ? now.x() - center.x() : now.y() - center.y()) < 1e-9);
            }
            QCOMPARE(grew, 1);
        }
    }

    // Dragging the handle drawn on the right makes the box wider as drawn. At 90 degrees clockwise, that
    // handle is on the frame's top edge, so the frame gets taller.
    void aTurnedHandleFollowsThePointer()
    {
        const QRectF start(0.3, 0.4, 0.4, 0.2);
        // 0.09 of the width at 16:9 is 0.16 of the height.
        auto res = canvasDraggedFrame(start, Qt::TopEdge, {0.09, 0}, false, -1, -1, false, {90, 16.0 / 9.0});
        QVERIFY(res);
        QCOMPARE(res->frame.width(), 0.4);
        QCOMPARE(res->frame.height(), 0.36);
        QCOMPARE(res->frame.center(), QPointF(0.545, 0.5));
        // Moving the handle along the box's other side does nothing.
        res = canvasDraggedFrame(start, Qt::TopEdge, {0, 0.1}, false, -1, -1, false, {90, 16.0 / 9.0});
        QVERIFY(res);
        QCOMPARE(res->frame, start);
        // When the box is upside down, the frame's right edge is drawn on the left.
        res = canvasDraggedFrame(start, Qt::RightEdge, {-0.1, 0}, false, -1, -1, false, {180, 16.0 / 9.0});
        QVERIFY(res);
        QCOMPARE(res->frame, QRectF(0.2, 0.4, 0.5, 0.2));
    }

    // When a turned box is moved, its center snaps, and the box stops when its center reaches the edge.
    void aTurnedBoxMovesByItsCenter()
    {
        constexpr Qt::Edges kAll = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;
        const QRectF start(0.1, 0.1, 0.4, 0.3);   // center (0.3, 0.25)
        const BoxTurn turn{90, 16.0 / 9.0};
        const auto stopped = canvasDraggedFrame(start, kAll, {-0.9, 0.9}, true, -1, -1, false, turn);
        QVERIFY(stopped);
        QCOMPARE(stopped->frame, QRectF(-0.2, 0.85, 0.4, 0.3));
        const auto snapped = canvasDraggedFrame(start, kAll, {0.197, 0.247}, true, 0.005, -1, false, turn);
        QVERIFY(snapped && snapped->snapX && snapped->snapY);
        QCOMPARE(snapped->frame, QRectF(0.3, 0.35, 0.4, 0.3));
        const auto free = canvasDraggedFrame(start, kAll, {0.197, 0.247}, false, 0.005, -1, false, turn);
        QVERIFY(free && !free->snapX && !free->snapY);
        QCOMPARE(free->frame, QRectF(0.297, 0.347, 0.4, 0.3));
    }

    // The size fields keep a turned box's center. Stepping the size up and down doesn't move the box.
    void theSizeFieldsKeepATurnedBoxsCenter()
    {
        const QRectF start(0.2, 0.2, 0.4, 0.2);
        QCOMPARE(*resizedFrame(start, Qt::Horizontal, 0.5, false, 30), QRectF(0.15, 0.2, 0.5, 0.2));
        QCOMPARE(*resizedFrame(start, Qt::Vertical, 0.3, true, 30), QRectF(0.1, 0.15, 0.6, 0.3));
        QCOMPARE(*resizedFrame(start, Qt::Horizontal, 1.5, true, 30), QRectF(-0.1, 0.05, 1.0, 0.5));
        QCOMPARE(*resizedFrame(start, Qt::Horizontal, 0.01, true, 30), QRectF(0.35, 0.275, 0.1, 0.05));
        QRectF f = start;
        for (int i = 0; i < 100; ++i)
            f = *resizedFrame(f, Qt::Horizontal, i % 2 ? 0.4 : 0.4053, false, 30);
        QCOMPARE(f, start);
    }

    // The align buttons put a turned box as drawn against the safe area. At 90 degrees, a box 0.4 by 0.18
    // on a 16:9 output is drawn 0.10125 of the width by 0.7111 of the height.
    void alignPutsATurnedBoxAsDrawnAgainstTheSafeArea()
    {
        const QRectF start(0.3, 0.4, 0.4, 0.18);   // center (0.5, 0.49)
        const BoxTurn turn{90, 16.0 / 9.0};
        const auto isNear = [](double a, double b) { return qAbs(a - b) < 0.0001; };
        QRectF f = alignedFrame(start, FrameAlign::Left, 0.06, 0.08, turn);
        QVERIFY(isNear(f.center().x() - 0.10125 / 2, 0.06));
        QCOMPARE(f.y(), start.y());
        QCOMPARE(f.size(), start.size());
        f = alignedFrame(start, FrameAlign::Right, 0.06, 0.08, turn);
        QVERIFY(isNear(f.center().x() + 0.10125 / 2, 0.94));
        f = alignedFrame(start, FrameAlign::Top, 0.06, 0.08, turn);
        QVERIFY(isNear(f.center().y() - 0.7111 / 2, 0.08));
        QCOMPARE(f.x(), start.x());
        f = alignedFrame(start, FrameAlign::Bottom, 0.06, 0.08, turn);
        QVERIFY(isNear(f.center().y() + 0.7111 / 2, 0.92));
        f = alignedFrame(start, FrameAlign::CenterV, 0.06, 0.08, turn);
        QVERIFY(isNear(f.center().y(), 0.5));
        // The box as drawn is too tall for the safe area, so it goes against the output's edge. 0.5 of the
        // width is 0.8889 of the height.
        f = alignedFrame(QRectF(0.2, 0.4, 0.5, 0.1), FrameAlign::Top, 0.06, 0.08, turn);
        QVERIFY(isNear(f.center().y(), 0.8889 / 2));
        // On a 4:3 output, the same box is drawn less tall.
        f = alignedFrame(start, FrameAlign::Top, 0.06, 0.08, {90, 4.0 / 3.0});
        QVERIFY(isNear(f.center().y() - 0.5333 / 2, 0.08));
    }

    void aTurnThatIsntANumberChangesNothing()
    {
        const QRectF box(0.2, 0.2, 0.4, 0.2);
        QVERIFY(!canvasDraggedFrame(box, Qt::RightEdge, {0.1, 0}, true, -1, -1, false, {qQNaN(), 1.5}));
        QVERIFY(!canvasDraggedFrame(box, Qt::RightEdge, {0.1, 0}, true, -1, -1, false, {30, 0}));
        QVERIFY(!canvasDraggedFrame(box, Qt::RightEdge, {qInf(), 0}, true, -1, -1, false, {30, 1.5}));
        QVERIFY(!resizedFrame(box, Qt::Horizontal, 0.5, false, qQNaN()));
        // Without the output's aspect ratio, a turned box stays where it is. An upright box doesn't need it.
        QVERIFY(!canvasDraggedFrame(box, Qt::RightEdge, {0.1, 0}, true, -1, -1, false, {30}));
        QCOMPARE(alignedFrame(box, FrameAlign::Left, 0.06, 0.08, {30}), box);
        QCOMPARE(alignedFrame(box, FrameAlign::Left, 0.06, 0.08).x(), 0.06);
    }

    // With the Width and Height fields (#400), the box keeps its position, stays on the output, and
    // is no smaller than kMinFrameSize. With the lock on, the other side scales with it.
    void theSizeFieldsResizeTheBox_data()
    {
        QTest::addColumn<int>("orientation");
        QTest::addColumn<double>("size");
        QTest::addColumn<bool>("locked");
        QTest::addColumn<QRectF>("expected");
        const int h = Qt::Horizontal, v = Qt::Vertical;
        QTest::newRow("width") << h << 0.5 << false << QRectF(0.2, 0.2, 0.5, 0.2);
        QTest::newRow("width, locked") << h << 0.5 << true << QRectF(0.2, 0.2, 0.5, 0.25);
        QTest::newRow("height, locked") << v << 0.3 << true << QRectF(0.2, 0.2, 0.6, 0.3);
        QTest::newRow("too wide") << h << 0.9 << false << QRectF(0.2, 0.2, 0.8, 0.2);
        QTest::newRow("too wide, locked") << h << 0.9 << true << QRectF(0.2, 0.2, 0.8, 0.4);
        QTest::newRow("too tall, locked") << v << 0.7 << true << QRectF(0.2, 0.2, 0.8, 0.4);
        QTest::newRow("too narrow") << h << 0.01 << false << QRectF(0.2, 0.2, 0.05, 0.2);
        QTest::newRow("too narrow, locked") << h << 0.01 << true << QRectF(0.2, 0.2, 0.1, 0.05);
        QTest::newRow("rounded") << h << 0.123456 << false << QRectF(0.2, 0.2, 0.1235, 0.2);
    }
    void theSizeFieldsResizeTheBox()
    {
        QFETCH(int, orientation);
        QFETCH(double, size);
        QFETCH(bool, locked);
        QFETCH(QRectF, expected);
        const auto res = resizedFrame(QRectF(0.2, 0.2, 0.4, 0.2), Qt::Orientation(orientation), size, locked);
        QVERIFY(res);
        QCOMPARE(*res, expected);
    }

    void aSizeThatIsntANumberChangesNothing()
    {
        QVERIFY(!resizedFrame(QRectF(0.2, 0.2, 0.4, 0.2), Qt::Horizontal, qQNaN(), true));
        QVERIFY(!resizedFrame(QRectF(0.2, 0.2, 0.4, qInf()), Qt::Horizontal, 0.5, false));
    }

private:
    void storeOverridesRaw(const QUuid &group, const QJsonArray &overrides)
    {
        QSqlQuery q(m_library->database());
        q.prepare("UPDATE song_group SET slide_overrides = ? WHERE id = ?");
        q.addBindValue(QString::fromUtf8(QJsonDocument(overrides).toJson(QJsonDocument::Compact)));
        q.addBindValue(group.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec());
    }
    QString storedOverridesRaw(const QUuid &group) const
    {
        QSqlQuery q(m_library->database());
        q.prepare("SELECT slide_overrides FROM song_group WHERE id = ?");
        q.addBindValue(group.toString(QUuid::WithoutBraces));
        return q.exec() && q.next() ? q.value(0).toString() : QString();
    }

    std::optional<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
};

QTEST_MAIN(TemplateTest)
#include "tst_template.moc"

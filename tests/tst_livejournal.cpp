#include "live/livejournal.h"
#include "live/livestate.h"
#include "scripture/itempassage.h"
#include "song/songlimits.h"
#include "template/templatejson.h"

#include <QJsonArray>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <algorithm>
#include <limits>

using namespace visualis;

namespace {

Song sample()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy to the World";   // public domain
    s.groups = {
        Group{QUuid::createUuid(), "Verse 1", "#0078cc", {"Joy to the world", "Let earth receive her King"}},
        Group{QUuid::createUuid(), "Chorus", "#cc004f", {"And heaven and nature sing"}},
    };
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id, s.groups[1].id, s.groups[1].id}, {}},
                      Arrangement{QUuid::createUuid(), "Short", {s.groups[1].id}, {}}};
    return s;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class LiveJournalTest : public QObject
{
    Q_OBJECT

private slots:
    // #206 review: a reading's passage over the caps is left out on reading the journal, with a
    // warning, and the journal still restores; capped, the biggest passage keeps it well under
    // the 4 MB readJournal accepts.
    void anOversizedPassageIsTrimmedNotFatal()
    {
        ServiceItem reading{QUuid::createUuid(), ServiceItem::Kind::Scripture, "Psalm 119", {}, {}, {}, "Psalm 119"};
        QJsonObject pasted;
        for (int i = 0; i < itempassage::kMaxPastedTranslations; ++i)
            pasted.insert(QStringLiteral("T%1").arg(i), QJsonObject{{"text", QString(itempassage::kMaxPastedLength, u'x')}});
        pasted.insert("BIG", QJsonObject{{"text", QString(itempassage::kMaxPastedLength * 4, u'x')}});
        reading.passage = {{"pasted", pasted}};
        LiveSnapshot s;
        s.song = sample();
        s.serviceItem = reading;
        s.savedAt = QDateTime::currentDateTimeUtc();

        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY2(r.snapshot->warnings.join('\n').contains("BIG"), qPrintable(r.snapshot->warnings.join('\n')));
        QVERIFY(!itempassage::pastedTranslations(r.snapshot->serviceItem->passage).contains("BIG"));

        // At the caps, the whole journal stays readable.
        LiveSnapshot capped = s;
        capped.serviceItem->passage = r.snapshot->serviceItem->passage;
        QVERIFY(snapshotToJson(capped).size() < 4 * 1024 * 1024);
        const SnapshotResult again = snapshotFromJson(snapshotToJson(capped));
        QVERIFY(again.snapshot);
        QVERIFY(again.snapshot->warnings.isEmpty());
    }

    // The props that were up (#376), in order, without the damaged ones.
    void thePropsReadBack()
    {
        LiveSnapshot s;
        s.props = {{.id = QUuid::createUuid(), .name = "Giving", .text = "Text\nGIVE", .bold = true, .place = PropPlace::Top},
                   {.id = QUuid::createUuid(), .name = "Logo", .kind = PropKind::Picture, .media = QUuid::createUuid(), .size = 0.2}};
        QVERIFY(!s.isEmpty());
        const LiveSnapshot read = *snapshotFromJson(snapshotToJson(s)).snapshot;
        QCOMPARE(read.props, s.props);
        QVERIFY(read.warnings.isEmpty());

        const LiveSnapshot damaged = *snapshotFromJson("{\"format\":\"visualis-live\",\"version\":1,\"props\":[7,"
                                                       "{\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10\",\"name\":\"Giving\","
                                                       "\"kind\":\"text\",\"text\":\"Hi\",\"glow\":1}]}").snapshot;
        QCOMPARE(damaged.props.size(), 1);
        QVERIFY(damaged.props.first().extra.isEmpty());
        QCOMPARE(damaged.warnings.size(), 1);
        const LiveSnapshot unreadable = *snapshotFromJson("{\"format\":\"visualis-live\",\"version\":1,\"props\":3}").snapshot;
        QVERIFY(unreadable.props.isEmpty());
        QCOMPARE(unreadable.warnings.size(), 1);
    }

    // The stage message (#373), and a damaged one that must not overflow the timer.
    void theStageMessageReadsBack()
    {
        LiveSnapshot s;
        s.stageMessage = {{QUuid::createUuid(), "Wrap up", 90},
                          QDateTime(QDate(2026, 12, 20), QTime(10, 30, 0, 250), QTimeZone::UTC)};
        QVERIFY(!s.isEmpty());
        QCOMPARE(snapshotFromJson(snapshotToJson(s)).snapshot->stageMessage, s.stageMessage);
        s.stageMessage = {{QUuid::createUuid(), "Slower", 0}, {}};
        QCOMPARE(snapshotFromJson(snapshotToJson(s)).snapshot->stageMessage, s.stageMessage);

        const auto read = [](const QByteArray &message) {
            return *snapshotFromJson("{\"format\":\"visualis-live\",\"version\":1,\"stageMessage\":" + message + "}")
                        .snapshot;
        };
        const LiveSnapshot huge = read("{\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10\",\"text\":\"Wrap up\","
                                       "\"clearAfter\":2000000000,\"clearsAt\":\"x\"}");
        QCOMPARE(huge.stageMessage.message.text, "Wrap up");
        QCOMPARE(huge.stageMessage.message.clearAfter, 0);
        QCOMPARE(huge.warnings.size(), 1);
        QVERIFY(!huge.stageMessage.clearsAt.isValid());
        const LiveSnapshot unreadable = read("7");
        QVERIFY(unreadable.stageMessage.isNull());
        QCOMPARE(unreadable.warnings.size(), 1);
    }

    // The stage timer (#372), running and paused, and one that can't be read.
    void theStageTimerReadsBack()
    {
        const QDateTime mark(QDate(2026, 12, 20), QTime(10, 30, 0, 250), QTimeZone::UTC);
        LiveSnapshot s;
        s.stageTimer = {{QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, 1800, {}, {}}, mark, {}};
        QVERIFY(!s.isEmpty());
        QCOMPARE(snapshotFromJson(snapshotToJson(s)).snapshot->stageTimer, s.stageTimer);
        s.stageTimer.pausedMs = -1250;
        QCOMPARE(snapshotFromJson(snapshotToJson(s)).snapshot->stageTimer, s.stageTimer);
        s.stageTimer = {{QUuid::createUuid(), "Service", StageTimer::Kind::Until, 300, QTime(10, 30), {}}, mark, {}};
        QCOMPARE(snapshotFromJson(snapshotToJson(s)).snapshot->stageTimer, s.stageTimer);

        const auto read = [](const QByteArray &fields) {
            return *snapshotFromJson("{\"format\":\"visualis-live\",\"version\":1" + fields + "}").snapshot;
        };
        const LiveSnapshot older = read("");
        QVERIFY(older.stageTimer.isNull());
        QVERIFY(older.warnings.isEmpty());
        const LiveSnapshot unreadable = read(",\"stageTimer\":7");
        QVERIFY(unreadable.stageTimer.isNull());
        QCOMPARE(unreadable.warnings.size(), 1);
        // Without the timer's mark, its reading is unknown, so it's reported and not started again.
        const LiveSnapshot noMark = read(",\"stageTimer\":{\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10\","
                                         "\"name\":\"Sermon\",\"kind\":\"count_up\",\"mark\":\"x\"}");
        QVERIFY(noMark.stageTimer.isNull());
        QCOMPARE(noMark.warnings.size(), 1);
        const LiveSnapshot badPause = read(",\"stageTimer\":{\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10\","
                                           "\"name\":\"Sermon\",\"kind\":\"count_up\",\"pausedMs\":\"x\","
                                           "\"mark\":\"2026-12-20T10:30:00.250Z\"}");
        QVERIFY(badPause.stageTimer.isNull());
        QCOMPARE(badPause.warnings.size(), 1);
    }

    // The live service item's time (#562).
    void theItemTimingRoundTrips()
    {
        LiveSnapshot s;
        s.itemTiming = {QUuid::createUuid(), QDateTime(QDate(2026, 12, 20), QTime(10, 30, 0, 250), QTimeZone::UTC), 300};
        QVERIFY(s.isEmpty());   // on its own it's nothing to come back to
        QCOMPARE(snapshotFromJson(snapshotToJson(s)).snapshot->itemTiming, s.itemTiming);
        s.itemTiming.plannedSeconds = 0;
        QCOMPARE(snapshotFromJson(snapshotToJson(s)).snapshot->itemTiming, s.itemTiming);

        const auto read = [](const QByteArray &fields) {
            return *snapshotFromJson("{\"format\":\"visualis-live\",\"version\":1" + fields + "}").snapshot;
        };
        const LiveSnapshot older = read("");
        QVERIFY(older.itemTiming.isNull());
        QVERIFY(older.warnings.isEmpty());
        const QByteArray item = "\"item\":\"0d9a7c52-6a0e-4f0b-8a49-5e4a0f7b1c22\"";
        for (const QByteArray &bad : {QByteArray("7"), "{" + item + "}", "{" + item + ",\"startedAt\":\"x\"}",
                                      QByteArray("{\"startedAt\":\"2026-12-20T10:30:00.250Z\"}")}) {
            const LiveSnapshot unreadable = read(",\"itemTiming\":" + bad);
            QVERIFY2(unreadable.itemTiming.isNull(), bad.constData());
            QCOMPARE(unreadable.warnings.size(), 1);
        }
    }

    // #93: the live item's service item and template, so recovery can render it again.
    void roundTripsTheServiceItemAndTemplate()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.name = "Ours";
        t.regions[0].style.fontFamily = "Georgia";
        t = *templateFromJson(templateToJson(t)).tmpl;
        ServiceItem item{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy", QUuid::createUuid(), {}, {"Verse 1", "Chorus"},
                         {}, {}, "4412", {}, {}};
        item.overrides = {{"template", t.id.toString(QUuid::WithoutBraces)}};
        LiveSnapshot s;
        s.song = sample();
        s.serviceItem = item;
        s.templates = {t};
        s.savedAt = QDateTime::currentDateTimeUtc();
        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->serviceItem, item);
        QCOMPARE(r.snapshot->templates, QList<Template>{t});

        // Every template the item used, in order: its own, a reading's reference one (#417), and
        // the slides' own (#531).
        Template other = t;
        other.id = QUuid::createUuid();
        other.name = "Theirs";
        other = *templateFromJson(templateToJson(other)).tmpl;
        LiveSnapshot several = s;
        several.templates = {other, t};
        const SnapshotResult withSeveral = snapshotFromJson(snapshotToJson(several));
        QVERIFY2(withSeveral.snapshot, qPrintable(withSeveral.error));
        QCOMPARE(withSeveral.snapshot->templates, several.templates);
        QVERIFY(withSeveral.snapshot->warnings.isEmpty());

        // #205: a scripture item's song keeps each group's region text.
        LiveSnapshot scripture = s;
        scripture.serviceItem->kind = ServiceItem::Kind::Scripture;
        scripture.serviceItem->passage = {{"translations", QJsonArray{"WEB"}}, {"breaks", QJsonObject{{"JHN.3.17", "before"}}}};
        scripture.song->groups[0].regionText = {{"main", "<i>For</i> God"}, {"reference", "John 3:16"},
                                                {"attribution", "KJV"}};
        const SnapshotResult read = snapshotFromJson(snapshotToJson(scripture));
        QVERIFY2(read.snapshot, qPrintable(read.error));
        QCOMPARE(read.snapshot->song, scripture.song);
        QCOMPARE(read.snapshot->serviceItem, scripture.serviceItem);   // its passage too (#206)

        LiveSnapshot plain;   // a library song in the built-in: neither is written
        plain.song = sample();
        const SnapshotResult p = snapshotFromJson(snapshotToJson(plain));
        QVERIFY(!p.snapshot->serviceItem && p.snapshot->templates.isEmpty());
    }

    // A journal from before #531 kept the item's template and a reading's reference template
    // under keys of their own. Both still come back.
    void anOlderJournalsTemplatesStillComeBack()
    {
        Template item = builtInLyricsTemplate(), reference = builtInScriptureTemplate();
        item.id = QUuid::createUuid();
        reference.id = QUuid::createUuid();
        item = *templateFromJson(templateToJson(item)).tmpl;
        reference = *templateFromJson(templateToJson(reference)).tmpl;
        LiveSnapshot s;
        s.song = sample();
        s.savedAt = QDateTime::currentDateTimeUtc();
        QJsonObject o = QJsonDocument::fromJson(snapshotToJson(s)).object();
        o["template"] = QJsonDocument::fromJson(templateToJson(item)).object();
        o["referenceTemplate"] = QJsonDocument::fromJson(templateToJson(reference)).object();
        const SnapshotResult r = snapshotFromJson(QJsonDocument(o).toJson());
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->templates, (QList<Template>{item, reference}));
        QVERIFY(r.snapshot->warnings.isEmpty());
    }

    // A template that can't be read is skipped with a warning. The others come back.
    void anUnreadableTemplateInTheListIsSkipped()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t = *templateFromJson(templateToJson(t)).tmpl;
        LiveSnapshot s;
        s.song = sample();
        s.templates = {t};
        s.savedAt = QDateTime::currentDateTimeUtc();
        QJsonObject o = QJsonDocument::fromJson(snapshotToJson(s)).object();
        o["templates"] = QJsonArray{"not a template", o.value("templates").toArray().first()};
        const SnapshotResult r = snapshotFromJson(QJsonDocument(o).toJson());
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->templates, QList<Template>{t});
        QCOMPARE(r.snapshot->warnings.size(), 1);
        QVERIFY2(r.snapshot->warnings[0].startsWith("templates[0]"), qPrintable(r.snapshot->warnings[0]));

        o["templates"] = "not a list";
        const SnapshotResult notList = snapshotFromJson(QJsonDocument(o).toJson());
        QVERIFY(notList.snapshot && notList.snapshot->templates.isEmpty());
        QCOMPARE(notList.snapshot->warnings.size(), 1);
    }

    // #128: the content layer held under a media item round-trips with its regions, style,
    // and transition; normal snapshots without held content omit it.
    void roundTripsHeldContent()
    {
        Content held;
        held.transition = {TransitionKind::Fade, 450};
        RegionStyle mainStyle = builtInLyricsTemplate().regions[0].style;
        mainStyle.fontFamily = QStringLiteral("Georgia");
        mainStyle.weight = 800;
        mainStyle.color = QStringLiteral("#ffcc00");
        mainStyle.hAlign = HAlign::Left;
        mainStyle.vAlign = VAlign::Bottom;
        mainStyle.lineHeight = 1.25;
        mainStyle.shadow = {true, QStringLiteral("#112233"), 0.75, 0.4, 0.005};
        mainStyle.outline = {QStringLiteral("#445566"), 0.002};
        mainStyle.rotation = 90;   // and past the left edge, as only a turned box can be (#401)
        mainStyle.frame = QRectF(-0.2, 0.4, 0.5, 0.1);
        mainStyle.flipV = true;
        // Drawn over the footer, as in a template that lists the footer first (#397).
        held.regions.insert(QStringLiteral("main"), {QStringLiteral("Joy to the world\nLet earth receive"), mainStyle, false, 1});

        RegionStyle footerStyle;
        footerStyle.frame = QRectF(0.1, 0.85, 0.8, 0.1);
        footerStyle.fontFamily = QStringLiteral("Avenir");
        held.regions.insert(QStringLiteral("footer"), {QStringLiteral("Public Domain"), footerStyle});
        held.regions.insert(QStringLiteral("reference"), {QStringLiteral("<i>John</i> 3:16"), footerStyle, true});

        LiveSnapshot s;
        s.serviceItem = ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Media, "Motion", QUuid::createUuid(),
                                    {}, {}, {}, {}, {}, {}, {}};
        s.slideIndex = 0;
        held.song = LayerSong{QUuid::createUuid(), QUuid::createUuid(), "Joy", "Isaac Watts", "24016"};
        held.shape = {4, 3};   // its template's (#603), which the journal doesn't have
        s.heldContent = held;
        s.savedAt = QDateTime::currentDateTimeUtc();

        const QByteArray json = snapshotToJson(s);
        const SnapshotResult r = snapshotFromJson(json);
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY(r.snapshot->warnings.isEmpty());
        QVERIFY(r.snapshot->heldContent.has_value());
        QCOMPARE(*r.snapshot->heldContent, held);

        held.shape = {};   // as every journal was before #603
        s.heldContent = held;
        const QByteArray unshaped = snapshotToJson(s);
        QVERIFY(!unshaped.contains("shape"));
        QCOMPARE(*snapshotFromJson(unshaped).snapshot->heldContent, held);

        LiveSnapshot plain;
        plain.song = sample();
        const QByteArray plainJson = snapshotToJson(plain);
        QVERIFY(!plainJson.contains("heldContent"));
        const SnapshotResult p = snapshotFromJson(plainJson);
        QVERIFY(p.snapshot && !p.snapshot->heldContent && p.snapshot->warnings.isEmpty());
    }

    // Pre-#128 journals have no "heldContent" key; they read cleanly with no warnings.
    void oldJournalWithoutHeldContentRestoresCleanly()
    {
        const QUuid asset = QUuid::createUuid();
        const QUuid itemId = QUuid::createUuid();
        const QByteArray old = QByteArrayLiteral(
            "{\"format\":\"visualis-live\",\"version\":1,\"slideIndex\":0,\"textCleared\":false,"
            "\"backgroundCleared\":false,\"backgroundAsset\":\"") + asset.toString(QUuid::WithoutBraces).toUtf8()
            + QByteArrayLiteral("\",\"serviceItem\":{\"id\":\"") + itemId.toString(QUuid::WithoutBraces).toUtf8()
            + QByteArrayLiteral("\",\"kind\":\"media\",\"title\":\"Countdown\",\"ref\":\"")
            + asset.toString(QUuid::WithoutBraces).toUtf8()
            + QByteArrayLiteral("\"},\"savedAt\":\"2026-11-29T10:00:00.000Z\"}");
        const SnapshotResult r = snapshotFromJson(old);
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY(!r.snapshot->heldContent);
        QVERIFY(r.snapshot->warnings.isEmpty());
        QCOMPARE(r.snapshot->background.background.mediaAsset(), asset);
        QVERIFY(r.snapshot->serviceItem && r.snapshot->serviceItem->kind == ServiceItem::Kind::Media);
    }

    void badHeldContentIsSkippedWithWarnings_data()
    {
        QTest::addColumn<QByteArray>("extra");
        QTest::addColumn<int>("expectedRegions");

        QTest::newRow("not an object") << QByteArrayLiteral(R"(,"heldContent":"bad")") << 0;
        QTest::newRow("no regions") << QByteArrayLiteral(R"(,"heldContent":{})") << 0;
        QTest::newRow("empty regions") << QByteArrayLiteral(R"(,"heldContent":{"regions":{}})") << 0;
        QTest::newRow("missing main")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"footer":{"text":"only footer"}}})") << 0;
        QTest::newRow("non-string text")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":42}}})") << 0;
        QTest::newRow("oversized text")
            << (QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":")")
                + QByteArray(songlimits::kCharactersPerSlide + 1, 'a')
                + QByteArrayLiteral(R"("}}})"))
            << 0;
        QByteArray tooMany = QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello"})");
        for (int i = 0; i < templatelimits::kRegions; ++i)
            tooMany += QByteArrayLiteral(R"(,"r)") + QByteArray::number(i) + QByteArrayLiteral(R"(":{"text":"x"})");
        tooMany += QByteArrayLiteral("}}");
        QTest::newRow("too many regions keeps up to limit") << tooMany << templatelimits::kRegions;

        QByteArray tooManyBeforeMain = QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello"})");
        for (int i = 0; i < templatelimits::kRegions; ++i)
            tooManyBeforeMain += QByteArrayLiteral(R"(,"a)") + QByteArray::number(i) + QByteArrayLiteral(R"(":{"text":"x"})");
        tooManyBeforeMain += QByteArrayLiteral("}}");
        QTest::newRow("too many regions sorting before main keeps main") << tooManyBeforeMain << templatelimits::kRegions;

        QByteArray tooManyNoMain = QByteArrayLiteral(R"(,"heldContent":{"regions":{)");
        for (int i = 0; i <= templatelimits::kRegions; ++i) {
            if (i > 0)
                tooManyNoMain += ',';
            tooManyNoMain += QByteArrayLiteral(R"("r)") + QByteArray::number(i) + QByteArrayLiteral(R"(":{"text":"x"})");
        }
        tooManyNoMain += QByteArrayLiteral("}}");
        QTest::newRow("too many regions without main") << tooManyNoMain << 0;

        QByteArray badAndLimitValid = QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello"},"bad":42)");
        for (int i = 0; i < templatelimits::kRegions - 1; ++i)
            badAndLimitValid += QByteArrayLiteral(R"(,"r)") + QByteArray::number(i) + QByteArrayLiteral(R"(":{"text":"x"})");
        badAndLimitValid += QByteArrayLiteral("}}");
        QTest::newRow("invalid region does not consume limit") << badAndLimitValid << templatelimits::kRegions;

        QTest::newRow("bad extra region skipped")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello"},"footer":{"text":42}}})")
            << 1;
        QTest::newRow("bad style falls back")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello","style":{"color":"not-a-color"}}}})")
            << 1;
        QTest::newRow("bad order draws first")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello","order":"top"}}})")
            << 1;
        QTest::newRow("order past the region limit draws first")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello","order":99}}})")
            << 1;
        QTest::newRow("bad transition falls back")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello"}},"transition":{"kind":"starwipe"}})")
            << 1;
        QTest::newRow("bad shape fills the output")
            << QByteArrayLiteral(R"(,"heldContent":{"regions":{"main":{"text":"Hello"}},"shape":"wide"})")
            << 1;
    }

    void badHeldContentIsSkippedWithWarnings()
    {
        QFETCH(QByteArray, extra);
        QFETCH(int, expectedRegions);

        const QUuid asset = QUuid::createUuid();
        const QByteArray json = QByteArrayLiteral(
            "{\"format\":\"visualis-live\",\"version\":1,\"slideIndex\":0,\"backgroundAsset\":\"")
            + asset.toString(QUuid::WithoutBraces).toUtf8() + "\"" + extra + "}";
        const SnapshotResult r = snapshotFromJson(json);
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->background.background.mediaAsset(), asset);   // the rest of the journal still restores
        const bool kept = expectedRegions > 0;
        QCOMPARE(r.snapshot->heldContent.has_value(), kept);
        QVERIFY(!r.snapshot->warnings.isEmpty());
        const QString allWarnings = r.snapshot->warnings.join('\n');
        if (kept) {
            QCOMPARE(r.snapshot->heldContent->regions.size(), expectedRegions);
            QCOMPARE(r.snapshot->heldContent->regions.value(QStringLiteral("main")).text, QStringLiteral("Hello"));
            QVERIFY2(!allWarnings.contains(QStringLiteral("not restored")), qPrintable(allWarnings));
        } else {
            QVERIFY2(r.snapshot->warnings.last().contains(QStringLiteral("not restored")), qPrintable(allWarnings));
        }
    }

    void unreadableTemplateLogsAWarningWithoutRejectingTheJournal()
    {
        const QUuid asset = QUuid::createUuid();
        const QByteArray json = QByteArrayLiteral(
            "{\"format\":\"visualis-live\",\"version\":1,\"slideIndex\":0,\"backgroundAsset\":\"")
            + asset.toString(QUuid::WithoutBraces).toUtf8()
            + QByteArrayLiteral("\",\"template\":{\"format\":\"wrong\"}}");
        const SnapshotResult r = snapshotFromJson(json);
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY(r.snapshot->templates.isEmpty());
        QCOMPARE(r.snapshot->background.background.mediaAsset(), asset);
        QVERIFY(!r.snapshot->warnings.isEmpty());
    }

    void repairedTemplateRestoresAndForwardsWarnings()
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.name = QStringLiteral("Custom");
        t.regions[0].style.fontFamily = QStringLiteral("Georgia");
        t.regions[0].style.color = QStringLiteral("#ffcc00");

        LiveSnapshot s;
        s.song = sample();
        s.templates = {t};
        s.slideIndex = 0;
        s.savedAt = QDateTime::currentDateTimeUtc();

        QByteArray json = snapshotToJson(s);
        QVERIFY(json.contains("#ffcc00"));
        json.replace("#ffcc00", "not-a-color");

        const SnapshotResult r = snapshotFromJson(json);
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->templates.size(), 1);
        QCOMPARE(r.snapshot->templates[0].regions[0].style.fontFamily, QStringLiteral("Georgia"));
        QCOMPARE(r.snapshot->templates[0].regions[0].style.color, QStringLiteral("#ffffff"));
        QCOMPARE(r.snapshot->warnings.size(), 1);
        QVERIFY2(r.snapshot->warnings[0].startsWith(QStringLiteral("templates[0]: ")),
                 qPrintable(r.snapshot->warnings[0]));
        QVERIFY2(r.snapshot->warnings[0].contains(QStringLiteral("color")),
                 qPrintable(r.snapshot->warnings[0]));
    }

    void roundTripsTheLiveState()
    {
        LiveSnapshot s;
        s.song = sample();
        s.arrangement = s.song->arrangements[0].id;
        s.slideIndex = 2;
        s.textCleared = true;
        // Paused (#361): a crash during a held frame comes back held. Unmuted (#506) stays unmuted.
        s.background = {BackgroundRef::media(QUuid::createUuid()), false, Transition{TransitionKind::Fade, 900}, true, false, false};
        s.savedAt = QDateTime::currentDateTimeUtc();

        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->song->title, QStringLiteral("Joy to the World"));
        QCOMPARE(r.snapshot->song->groups, s.song->groups);
        QCOMPARE(r.snapshot->arrangement, s.arrangement);
        QCOMPARE(r.snapshot->slideIndex, 2);
        QVERIFY(r.snapshot->textCleared);
        QCOMPARE(r.snapshot->background, s.background);
        QVERIFY(!r.snapshot->skippedBackgroundUrl);
        QCOMPARE(r.snapshot->savedAt.toMSecsSinceEpoch(), s.savedAt.toMSecsSinceEpoch());
        QVERIFY(r.snapshot->service.isNull() && r.snapshot->item.isNull());
    }

    // #360: a crash while black or on the logo comes back covered.
    void roundTripsTheCover()
    {
        LiveSnapshot s;
        s.song = sample();
        s.savedAt = QDateTime::currentDateTimeUtc();
        for (LiveState::Cover cover : {LiveState::Cover::None, LiveState::Cover::Black, LiveState::Cover::Logo}) {
            s.cover = cover;
            const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
            QVERIFY2(r.snapshot, qPrintable(r.error));
            QCOMPARE(r.snapshot->cover, cover);
            QVERIFY(r.snapshot->warnings.isEmpty());
        }
    }

    // A cover it can't read comes back black: what it hid stays hidden.
    void anUnreadableCoverComesBackBlack()
    {
        LiveSnapshot s;
        s.song = sample();
        QJsonObject o = QJsonDocument::fromJson(snapshotToJson(s)).object();
        o["cover"] = "sparkles";
        const SnapshotResult r = snapshotFromJson(QJsonDocument(o).toJson());
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->cover, LiveState::Cover::Black);
        QCOMPARE(r.snapshot->warnings.size(), 1);
    }

    void keepsTheServiceAndItem()
    {
        LiveSnapshot s;
        s.song = sample();
        s.slideIndex = 1;
        s.service = QUuid::createUuid();
        s.item = QUuid::createUuid();
        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->service, s.service);
        QCOMPARE(r.snapshot->item, s.item);
        QVERIFY(!r.snapshot->fromNoService);

        // A passage looked up while that service ran (#416) came from no service.
        s.fromNoService = true;
        const SnapshotResult lookedUp = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(lookedUp.snapshot, qPrintable(lookedUp.error));
        QVERIFY(lookedUp.snapshot->fromNoService);
    }

    void aBackgroundAloneIsKept()
    {
        LiveSnapshot s;
        s.background = {BackgroundRef::media(QUuid::createUuid()), true, {}};
        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY(r.snapshot && !r.snapshot->song);
        QCOMPARE(r.snapshot->background, s.background);
        QVERIFY(!r.snapshot->isEmpty());
        QVERIFY(LiveSnapshot{}.isEmpty());
    }

    // #574: after a crash, the background gets back the playlist it was moving through.
    void roundTripsTheBackgroundsPlaylist()
    {
        LiveSnapshot s;
        s.background = {BackgroundRef::media(QUuid::createUuid()), false, {}};
        QVERIFY(!snapshotToJson(s).contains("backgroundPlaylist"));
        QVERIFY(snapshotFromJson(snapshotToJson(s)).snapshot->background.playlist.isNull());

        s.background.playlist = QUuid::createUuid();
        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->background, s.background);
    }

    // #361: a journal from before the pause was saved comes back playing.
    void anOlderJournalComesBackPlaying()
    {
        const QUuid asset = QUuid::createUuid();
        const QByteArray json = QByteArrayLiteral(
            "{\"format\":\"visualis-live\",\"version\":1,\"slideIndex\":0,\"backgroundCleared\":false,"
            "\"backgroundAsset\":\"") + asset.toString(QUuid::WithoutBraces).toUtf8() + "\"}";
        const SnapshotResult r = snapshotFromJson(json);
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->background.background.mediaAsset(), asset);
        QVERIFY(!r.snapshot->background.paused);
        QCOMPARE(r.snapshot->background.muted, std::nullopt);   // as its end action says (#506)
    }

    // A solid color background (#399) is restored from the journal as the color. A snapshot whose only
    // live state is a color isn't empty, so recovery restores the color after a crash.
    void aColorBackgroundRoundTrips()
    {
        LiveSnapshot s;
        QVERIFY(s.isEmpty());
        s.background.background = BackgroundRef::solid("#336699");
        QVERIFY(!s.isEmpty());
        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QCOMPARE(r.snapshot->background.background, BackgroundRef::solid("#336699"));
        QVERIFY(!r.snapshot->skippedBackgroundUrl);
        QVERIFY(!r.snapshot->isEmpty());
    }

    // #98: before the background layer, a journal held the background video's file URL. It
    // can't be turned into an asset, so it's dropped (and recovery says so in the log).
    void aJournalWithABackgroundUrlDropsIt()
    {
        const QByteArray old = "{\"format\":\"visualis-live\",\"version\":1,\"slideIndex\":-1,"
                               "\"backgroundCleared\":true,\"background\":\"file:///Users/op/Motions/blue.mp4\","
                               "\"savedAt\":\"2026-11-23T10:00:00.000Z\"}";
        const SnapshotResult r = snapshotFromJson(old);
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY(r.snapshot->skippedBackgroundUrl);
        QCOMPARE(r.snapshot->background.background.mediaAsset(), QUuid());
        QVERIFY(r.snapshot->background.cleared);

        const QByteArray none = "{\"format\":\"visualis-live\",\"version\":1,\"background\":\"\"}";
        QVERIFY(!snapshotFromJson(none).snapshot->skippedBackgroundUrl);
    }

    void writesAndReadsAFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("live.json");
        QVERIFY(!readJournal(path).snapshot && readJournal(path).error.isEmpty());   // none yet: not an error

        LiveSnapshot s;
        s.song = sample();
        s.slideIndex = 1;
        QString error;
        QVERIFY2(writeJournal(path, s, &error), qPrintable(error));
        QCOMPARE(readJournal(path).snapshot->slideIndex, 1);

        s.slideIndex = 2;   // overwritten in place
        QVERIFY(writeJournal(path, s));
        QCOMPARE(readJournal(path).snapshot->slideIndex, 2);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files), QStringList{"live.json"});   // no temp files left
    }

    // Written on the GUI thread on every slide change, so it must stay cheap.
    // A shared CI runner can stall one run (#108), so the whole run gets three tries. Each
    // run is a mean over 100 writes, so a cost that only some writes pay still fails all three.
    void writingIsCheap()
    {
        QTemporaryDir dir;
        LiveSnapshot s;
        s.song = sample();
        constexpr int writes = 100;
        double best = std::numeric_limits<double>::max();
        for (int run = 0; run < 3 && best >= 5; ++run) {
            QElapsedTimer timer;
            timer.start();
            for (int i = 0; i < writes; ++i) {
                s.slideIndex = i % 3;
                QVERIFY(writeJournal(dir.filePath("live.json"), s));
            }
            best = std::min(best, timer.nsecsElapsed() / 1e6 / writes);
        }
        qInfo() << "journal write:" << best << "ms";
        QVERIFY2(best < 5, qPrintable(QString::number(best)));
    }

    void badJournalsAreRefusedNotFatal_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("garbage") << QByteArray("\x00\xff{{not json", 12);
        QTest::newRow("truncated") << snapshotToJson(LiveSnapshot{sample(), {}, 1}).left(40);
        QTest::newRow("array") << QByteArray("[1,2,3]");
        QTest::newRow("other format") << QByteArray(R"({"format":"visualis-song","version":1})");
        QTest::newRow("newer") << QByteArray(R"({"format":"visualis-live","version":99})");
        QTest::newRow("bad song") << QByteArray(R"({"format":"visualis-live","version":1,"song":{"title":5}})");
    }

    void badJournalsAreRefusedNotFatal()
    {
        QFETCH(QByteArray, json);
        const SnapshotResult r = snapshotFromJson(json);
        QVERIFY(!r.snapshot);
        QVERIFY(!r.error.isEmpty());
    }

    void restoreBringsBackTheSlideAndClears()
    {
        const Song song = sample();
        LiveState live;
        QSignalSpy changed(&live, &LiveState::changed);
        live.restore(liveSong(song, song.arrangements[0].id, templateSet({}), {}), 2, true, BackgroundLayer{.cleared = true});
        QCOMPARE(changed.count(), 1);
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.groupLabel(), QStringLiteral("Chorus"));
        QVERIFY(live.textCleared() && live.backgroundCleared());
        QCOMPARE(live.arrangementId(), song.arrangements[0].id);
    }

    void restoreUsesTheSavedArrangement()
    {
        const Song song = sample();
        LiveState live;
        live.restore(liveSong(song, song.arrangements[1].id, templateSet({}), {}), 0, false);
        QCOMPARE(live.slideCount(), 1);   // "Short": just the chorus
        QCOMPARE(live.currentText(), QStringLiteral("And heaven and nature sing"));
    }

    void restoreWithAnIndexThatNoLongerFitsShowsNoSlide()
    {
        const Song song = sample();
        LiveState live;
        live.restore(liveSong(song, {}, templateSet({}), {}), 40, false);
        QCOMPARE(live.songTitle(), song.title);
        QVERIFY(!live.hasSlide());
    }

    // A presentation slide (#345) left on screen under a media item comes back with its image.
    // Its regions are the template's regions, all blank.
    void heldContentKeepsAPresentationSlidesImage()
    {
        Content held;
        held.regions.insert(QStringLiteral("main"), {QString(), RegionStyle{}});
        held.image = QStringLiteral("/Library/media/ab/abcd.png");
        LiveSnapshot s;
        s.serviceItem = ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Media, "Motion", QUuid::createUuid(),
                                    {}, {}, {}, {}, {}, {}, {}};
        s.heldContent = held;
        s.savedAt = QDateTime::currentDateTimeUtc();
        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY(r.snapshot->warnings.isEmpty());
        QCOMPARE(r.snapshot->heldContent->image, held.image);

        // The live presentation itself comes back with its images, because they're in its song.
        ServiceItem deck{QUuid::createUuid(), ServiceItem::Kind::Presentation, "Sermon", QUuid::createUuid(),
                         {}, {}, {}, {}, {}, {}, {}};
        Song song;
        song.title = deck.title;
        song.groups = {Group{deck.id, deck.title, {}, {QString(), QString()}}};
        song.groups[0].slideImages = {"/Library/media/ab/1.png", "/Library/media/cd/2.png"};
        const LiveItem shown = liveItem(deck, song, templateSet({}), {});
        LiveSnapshot onDeck;
        onDeck.serviceItem = deck;
        onDeck.song = shown.song;
        onDeck.slideIndex = 1;
        onDeck.savedAt = QDateTime::currentDateTimeUtc();
        const SnapshotResult back = snapshotFromJson(snapshotToJson(onDeck));
        QVERIFY2(back.snapshot, qPrintable(back.error));
        QCOMPARE(liveItem(*back.snapshot->serviceItem, back.snapshot->song, templateSet({}), {}), shown);
        QCOMPARE(shown.slides[1].content->image, QStringLiteral("/Library/media/cd/2.png"));

        // Lyrics have no image, and their journal entry has no key for one.
        held.image.clear();
        s.heldContent = held;
        QVERIFY(!snapshotToJson(s).contains("\"image\""));
    }

    // #385, #387: a lower third held across another slide (or cleared) survives the crash journal,
    // including its resolved output route.
    void heldLowerThirdRoundTrips()
    {
        Content lt;
        lt.regions.insert(QStringLiteral("main"), {QStringLiteral("Pastor Jane Doe"), RegionStyle{}});
        lt.transition = {TransitionKind::Fade, 250};
        lt.route = LowerThirdRoute::Livestream;

        LiveSnapshot s;
        s.heldLowerThird = lt;
        s.lowerThirdCleared = true;
        s.savedAt = QDateTime::currentDateTimeUtc();
        QVERIFY(!s.isEmpty());

        const SnapshotResult r = snapshotFromJson(snapshotToJson(s));
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY(r.snapshot->warnings.isEmpty());
        QCOMPARE(r.snapshot->heldLowerThird, std::optional<Content>(lt));
        QCOMPARE(r.snapshot->heldLowerThird->route, LowerThirdRoute::Livestream);
        QVERIFY(r.snapshot->lowerThirdCleared);
        QVERIFY(!r.snapshot->isEmpty());

        // An invalid route in the journal warns and falls back to Both.
        QJsonObject obj = QJsonDocument::fromJson(snapshotToJson(s)).object();
        QJsonObject held = obj["heldLowerThird"].toObject();
        held["route"] = "stage";
        obj["heldLowerThird"] = held;
        const SnapshotResult bad = snapshotFromJson(QJsonDocument(obj).toJson());
        QVERIFY2(bad.snapshot, qPrintable(bad.error));
        QCOMPARE(bad.snapshot->warnings.size(), 1);
        QCOMPARE(bad.snapshot->heldLowerThird->route, LowerThirdRoute::Both);

        // A lower third always has the output's shape (#603), even in a journal edited by hand.
        held["route"] = "livestream";
        held["shape"] = "4:3";
        obj["heldLowerThird"] = held;
        const SnapshotResult shaped = snapshotFromJson(QJsonDocument(obj).toJson());
        QVERIFY2(shaped.snapshot, qPrintable(shaped.error));
        QCOMPARE(shaped.snapshot->warnings.size(), 1);
        QCOMPARE(shaped.snapshot->heldLowerThird, std::optional<Content>(lt));
    }

    // The held lyrics come back even when the journal doesn't name their song (#378), as in journals
    // written before #378, or when the name can't be read.
    void heldLyricsDoNotNeedTheirSong_data()
    {
        QTest::addColumn<QByteArray>("song");
        QTest::addColumn<int>("warnings");
        QTest::newRow("before #378") << QByteArray() << 0;
        QTest::newRow("bad id") << QByteArrayLiteral(R"(,"song":{"id":"nonsense","title":"Joy"})") << 1;
        QTest::newRow("not an object") << QByteArrayLiteral(R"(,"song":7)") << 1;
    }
    void heldLyricsDoNotNeedTheirSong()
    {
        QFETCH(QByteArray, song);
        QFETCH(int, warnings);
        const SnapshotResult r = snapshotFromJson(
            QByteArrayLiteral(R"({"format":"visualis-live","version":1,"heldContent":{"regions":{"main":{"text":"Hello"}})")
            + song + "}}");
        QVERIFY2(r.snapshot, qPrintable(r.error));
        QVERIFY(r.snapshot->heldContent);
        QCOMPARE(r.snapshot->heldContent->regions["main"].text, QStringLiteral("Hello"));
        QVERIFY(!r.snapshot->heldContent->song);
        QCOMPARE(r.snapshot->warnings.size(), warnings);
    }
};

QTEST_GUILESS_MAIN(LiveJournalTest)
#include "tst_livejournal.moc"

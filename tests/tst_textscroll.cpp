#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/textscroll.h"
#include "output/regionlayout.h"
#include "output/scrollline.h"

#include "audiencetext.h"

#include <QFontMetricsF>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;
using namespace audiencetext;

namespace {

const QString kGap(3, QChar(0x2003));

RegionStyle tickerBox(ScrollDirection direction = ScrollDirection::Left, double speed = 0.1)
{
    RegionStyle style = lyricBox();
    style.scroll = {direction, speed};
    return style;
}

Template tickerTemplate(const RegionStyle &style)
{
    Template t = builtInLyricsTemplate();
    t.id = QUuid::createUuid();
    t.regions[0].style = style;
    return t;
}

// A song with a slide for each of `slides`, through a template whose text has `style`. The same `song` id makes it a
// new rendering of the same item.
LiveItem notices(const QStringList &slides, const RegionStyle &style = tickerBox(), const QUuid &song = QUuid::createUuid())
{
    Song s;
    s.id = song;
    s.title = QStringLiteral("Notices");
    s.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, slides}};
    const Template t = tickerTemplate(style);
    s.defaultTemplate = t.id;
    return liveSong(s, {}, templateSet({t}), {});
}

// A lower third whose text scrolls.
LiveItem lowerThird(const QString &text)
{
    Template t = builtInLowerThirdTemplate();
    t.id = QUuid::createUuid();
    for (TextRegion &region : t.regions)
        region.style.scroll = {ScrollDirection::Left, 0.1};
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Text;
    item.title = QStringLiteral("Notice");
    item.body = text;
    item.overrides = QJsonObject{{"template", t.id.toString(QUuid::WithoutBraces)}};
    return liveItem(item, std::nullopt, templateSet({t}), {});
}

// A TextScroll on a clock that the test moves.
struct Ticker
{
    Ticker()
    {
        scroll.setClock([this] { return clock; });
    }

    std::optional<ScrollPass> pass(const char *layer = "content")
    {
        const QVariantMap passes = scroll.passes(QLatin1String(layer));
        return passes.contains("main") ? std::optional(passes.value("main").value<ScrollPass>()) : std::nullopt;
    }
    double phase(const char *layer = "content") { return pass(layer).value_or(ScrollPass{0, -1}).phaseAt(double(clock)); }

    qint64 clock = 1'000'000;
    LiveState live;
    TextScroll scroll{&live};
};

} // namespace

// Text that scrolls through its box as one line (#599).
class TextScrollTest : public QObject, private AudienceText
{
    Q_OBJECT

private slots:
    void theLineHoldsEveryTypedLineWithSomethingToSee_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("line");
        QTest::newRow("one line") << "Lunch at noon" << "Lunch at noon";
        QTest::newRow("two lines") << "Lunch\nChoir" << "Lunch" + kGap + "Choir";
        QTest::newRow("empty lines") << "\nLunch\n\n \t \nChoir\n" << "Lunch" + kGap + "Choir";
        QTest::newRow("spaces around a line") << "  Lunch \n Choir" << "Lunch" + kGap + "Choir";
        QTest::newRow("QML's line break") << "Lunch\u2028Choir" << "Lunch" + kGap + "Choir";
    }

    void theLineHoldsEveryTypedLineWithSomethingToSee()
    {
        QFETCH(QString, text);
        QTEST(scrollLine(region(text, tickerBox()), kWide).text, "line");
    }

    void onlyPlainTextWithSomethingToSeeScrolls()
    {
        QVERIFY(textScrolls(region("Lunch", tickerBox())));
        QVERIFY(textScrolls(region("Lunch", tickerBox(ScrollDirection::Right))));
        QVERIFY(!textScrolls(region("Lunch")));
        QVERIFY(!textScrolls(region("", tickerBox())));
        QVERIFY(!textScrolls(region(" \n\t\n", tickerBox())));
        QVERIFY(!textScrolls(region("Lunch", tickerBox(), /*styled=*/true)));
        QCOMPARE(scrollPassMs(region("Lunch"), kWide), 0.0);
        QCOMPARE(scrollPassMs(region("Lunch", tickerBox()), {}), 0.0);
    }

    // Neither the width of the box nor the style's smallest size changes the size.
    void theLineHasTheLargestSizeThatFitsTheBoxsHeight()
    {
        const QString longText = QStringLiteral("Lunch follows the second service. ").repeated(20);
        RegionStyle style = tickerBox();
        QCOMPARE(scrollLine(region(longText, style), kWide).pixelSize, 92);   // 0.085 of 1080
        style.growToFit = true;
        QCOMPARE(scrollLine(region("Lunch", style), kWide).pixelSize, 92);
        style.growToFit = false;
        style.minSize = style.maxSize;
        style.frame.setHeight(0.05);   // 54 px
        const int size = scrollLine(region(longText, style), kWide).pixelSize;
        const auto height = [&](int pixelSize) { return QFontMetricsF(RegionLayout(style, kWide).font(pixelSize)).height(); };
        QVERIFY2(height(size) <= 54 && height(size + 2) > 54, qPrintable(QString::number(size)));
        style.fill.enabled = true;
        style.fill.padding = 0.01;   // 11 px on each side
        const int padded = scrollLine(region(longText, style), kWide).pixelSize;
        QVERIFY2(height(padded) <= 32 && height(padded + 2) > 32, qPrintable(QString::number(padded)));
    }

    void aPassCrossesTheTextAndTheBox()
    {
        const auto ms = [](const RegionStyle &style, const QString &text = QStringLiteral("Lunch"), QSize size = kWide) {
            return scrollPassMs(region(text, style), size);
        };
        const RegionStyle style = tickerBox();
        const double textWidth = QFontMetricsF(RegionLayout(style, kWide).font(92)).horizontalAdvance("Lunch");
        // The box is 768 px wide, and the text moves 192 px each second.
        QVERIFY2(qAbs(ms(style) - (textWidth + 768) / 192 * 1000) < 20, qPrintable(QString::number(ms(style))));
        QCOMPARE(ms(tickerBox(ScrollDirection::Right)), ms(style));
        QCOMPARE(ms(tickerBox(ScrollDirection::Left, 0.2)), ms(style) / 2);
        RegionStyle spaced = style;
        spaced.letterSpacing = 0.5;   // 46 px after each of the five letters
        QVERIFY2(qAbs(ms(spaced) - ms(style) - 5 * 46 / 192.0 * 1000) < 20, qPrintable(QString::number(ms(spaced))));
        RegionStyle padded = style;
        padded.fill.enabled = true;
        padded.fill.padding = 0.02;   // 22 px on each side
        QVERIFY2(qAbs(ms(style) - ms(padded) - 44 / 192.0 * 1000) < 1, qPrintable(QString::number(ms(padded))));
        // The speed is a share of the output's width, so the box takes 4 s of any output.
        const double crossing = textWidth / 192 * 1000;
        QVERIFY(qAbs(ms(style, "Lunch", measuringSize(4.0 / 3)) - 4000 - crossing * 1920 / 1440) < 20);
        QVERIFY(qAbs(ms(style, "Lunch", measuringSize(9.0 / 16)) - 4000 - crossing * 1920 / 608) < 40);
    }

    void scrollingTextIsNeverCutAndHasNoMarkers()
    {
        const QString longText = QStringLiteral("Lunch follows the second service.\n").repeated(20);
        QVERIFY(textIsCut(region(longText), kWide));
        RegionStyle style = tickerBox();
        QVERIFY(!textIsCut(region(longText, style), kWide));
        QVERIFY(textIsCut(region(longText, style, /*styled=*/true), kWide));
        style.list = TextList::Number;
        QVERIFY(!style.isList());
        QCOMPARE(drawnMarkers(region("Lunch\nChoir", style), kWide, 92, 92).size(), 0);
        QCOMPARE(drawnIndent(region("Lunch\nChoir", style), kWide, 92), 0);
    }

    void aPhaseIsTheShareOfThePassThatIsOver()
    {
        const ScrollPass pass{1000, 8000};
        QCOMPARE(pass.phaseAt(1000), 0.0);
        QCOMPARE(pass.phaseAt(3000), 0.25);
        QCOMPARE(pass.phaseAt(8999), 7999 / 8000.0);
        QCOMPARE(pass.phaseAt(9000), 0.0);
        QCOMPARE(pass.phaseAt(1000 + 100 * 8000 + 2000), 0.25);
        QCOMPARE(pass.phaseAt(990), 0.0);   // a view's time can be a little before the clock
        QCOMPARE(ScrollPass{}.phaseAt(5000), 0.0);
    }

    void onlyScrollingTextHasAPass()
    {
        Ticker t;
        QVERIFY(!t.pass());
        t.live.show(notices({"Lunch"}, lyricBox()), 0);
        QVERIFY(!t.pass());
        t.live.show(notices({"Lunch"}), 0);
        QVERIFY(t.pass());
        QCOMPARE(t.pass()->ms, scrollPassMs(region("Lunch", tickerBox()), kWide));
        QVERIFY(!t.pass("lowerThird"));
    }

    void theTextStartsWhenItsSlideGoesLive()
    {
        Ticker t;
        t.live.show(notices({"Lunch", "Choir"}), 0);
        t.clock += 700;
        QCOMPARE(t.pass()->startedAt, 1'000'000.0);
        t.live.next();
        QCOMPARE(t.pass()->startedAt, 1'000'700.0);
        t.clock += 900;
        t.live.previous();   // back to the first text, which starts again
        QCOMPARE(t.pass()->startedAt, 1'001'600.0);
    }

    void theSameSlideAgainKeepsItsPlace()
    {
        Ticker t;
        t.live.show(notices({"Lunch", "Choir"}), 0);
        t.clock += 700;
        t.live.goToSlide(0);
        t.live.goToBlack();
        t.live.goToBlack();
        QCOMPARE(t.pass()->startedAt, 1'000'000.0);
    }

    void aNewStyleKeepsThePhase()
    {
        Ticker t;
        const QUuid song = QUuid::createUuid();
        t.live.show(notices({"Lunch"}, tickerBox(), song), 0);
        t.clock += 3000;
        const double before = t.phase();
        QVERIFY(before > 0.2);
        QVERIFY(t.live.update(notices({"Lunch"}, tickerBox(ScrollDirection::Left, 0.2), song)));
        QVERIFY(qAbs(t.phase() - before) < 1e-6);
        QCOMPARE(t.pass()->ms, scrollPassMs(region("Lunch", tickerBox(ScrollDirection::Left, 0.2)), kWide));

        RegionStyle colored = tickerBox(ScrollDirection::Left, 0.2);
        colored.color = QStringLiteral("#ff0000");
        QVERIFY(t.live.update(notices({"Lunch"}, colored, song)));
        QVERIFY(qAbs(t.phase() - before) < 1e-6);

        // Turned off and on again, it starts from the beginning.
        QVERIFY(t.live.update(notices({"Lunch"}, lyricBox(), song)));
        QVERIFY(!t.pass());
        QVERIFY(t.live.update(notices({"Lunch"}, tickerBox(), song)));
        QCOMPARE(t.phase(), 0.0);
    }

    void anotherOutputShapeKeepsThePhase()
    {
        Ticker t;
        QSignalSpy changed(&t.scroll, &TextScroll::outputChanged);
        t.live.show(notices({"Lunch"}), 0);
        t.clock += 3000;
        const double before = t.phase();
        const double ms = t.pass()->ms;
        t.scroll.setOutputAspect(4.0 / 3);
        QCOMPARE(changed.size(), 1);
        QVERIFY(t.pass()->ms > ms);
        QVERIFY(qAbs(t.phase() - before) < 1e-6);
        t.scroll.setOutputAspect(4.0 / 3);
        t.scroll.setOutputAspect(0);
        t.scroll.setOutputAspect(qQNaN());
        QCOMPARE(changed.size(), 1);
    }

    void clearAndShowStartsAgain()
    {
        Ticker t;
        t.live.show(notices({"Lunch"}), 0);
        t.clock += 3000;
        t.live.clearText();
        QVERIFY(!t.pass());
        t.clock += 500;
        t.live.goToSlide(0);
        QCOMPARE(t.pass()->startedAt, 1'003'500.0);
    }

    // The crash journal has no time for the text.
    void aRecoveredSlideStartsAgain()
    {
        Ticker t;
        t.clock += 4000;
        QVERIFY(t.live.restore(notices({"Lunch", "Choir"}), 1, false));
        QCOMPARE(t.pass()->startedAt, 1'004'000.0);
    }

    // A media item leaves the text layer as it is, and a lower third has a layer of its own.
    void theLayersStartOnTheirOwn()
    {
        Ticker t;
        t.live.show(notices({"Lunch"}), 0);
        t.clock += 1000;
        t.live.show(lowerThird("Welcome"), 0);
        QCOMPARE(t.pass()->startedAt, 1'000'000.0);
        QCOMPARE(t.pass("lowerThird")->startedAt, 1'001'000.0);
        t.clock += 1000;
        t.live.clearLowerThird();
        QVERIFY(!t.pass("lowerThird"));
        QCOMPARE(t.pass()->startedAt, 1'000'000.0);
        const QUuid video = QUuid::createUuid();
        t.live.setMediaCheck([](const QUuid &) { return MediaCheck{MediaStatus::Ok, "/v.mov", MediaAsset::Kind::Video}; });
        ServiceItem media;
        media.id = QUuid::createUuid();
        media.kind = ServiceItem::Kind::Media;
        media.ref = video;
        t.live.show(liveItem(media, std::nullopt, templateSet({}), {}), 0);
        QCOMPARE(t.pass()->startedAt, 1'000'000.0);
        t.clock += 1000;
        t.live.show(notices({"Choir"}), 0);
        QCOMPARE(t.pass()->startedAt, 1'003'000.0);
    }

    // A view can hear LiveState.changed() before TextScroll does.
    void aViewThatAsksFirstGetsTheNewTime()
    {
        qint64 clock = 5000;
        LiveState live;
        std::unique_ptr<TextScroll> scroll;
        QList<double> starts;
        connect(&live, &LiveState::changed, this, [&] {
            starts << scroll->passes("content").value("main").value<ScrollPass>().startedAt;
        });
        scroll = std::make_unique<TextScroll>(&live);
        scroll->setClock([&] { return clock; });
        live.show(notices({"Lunch", "Choir"}), 0);
        clock += 250;
        live.next();
        QCOMPARE(starts, (QList<double>{5000, 5250}));
        live.disconnect(this);
    }

    // The steps follow an animation's own time, and close a small gap to the clock without a visible jump.
    void aViewsTimeFollowsTheClockSmoothly()
    {
        Ticker t;
        t.clock = 10'000;
        double elapsed = 0;
        double offset = 10'000;
        double largestStep = 0;
        // An animation at 60 Hz whose own clock runs 1% slow, for ten minutes.
        for (int frame = 1; frame <= 36'000; ++frame) {
            t.clock = 10'000 + qRound64(frame * 1000 / 60.0);
            const double before = elapsed + offset;
            elapsed += 0.99 * 1000 / 60.0;
            offset = t.scroll.steer(elapsed, offset);
            largestStep = std::max(largestStep, std::abs(elapsed + offset - before - 1000 / 60.0));
        }
        QVERIFY2(qAbs(elapsed + offset - double(t.clock)) < 12, qPrintable(QString::number(elapsed + offset - double(t.clock))));
        QVERIFY2(largestStep < 0.5, qPrintable(QString::number(largestStep)));
        t.clock += 60'000;   // a stall
        offset = t.scroll.steer(elapsed, offset);
        QCOMPARE(elapsed + offset, double(t.clock));
    }
};

QTEST_MAIN(TextScrollTest)
#include "tst_textscroll.moc"

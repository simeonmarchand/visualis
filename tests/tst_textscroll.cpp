#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/textscroll.h"
#include "library/templatelibrary.h"
#include "output/outputcontroller.h"
#include "output/regionlayout.h"
#include "output/scrollline.h"
#include "output/stagelayout.h"
#include "output/testpattern.h"

#include "audiencetext.h"
#include "outputharness.h"

#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QRegularExpression>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;
using namespace audiencetext;

namespace {

const QString kNotice = QStringLiteral("notice");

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

// The slides of notices() through a template that puts a box with `notice` along the bottom of every slide. The box's
// text scrolls.
LiveItem overNotice(const QStringList &slides, const QString &notice, const RegionStyle &style = lyricBox(),
                    const RegionStyle &noticeStyle = tickerBox())
{
    Song s;
    s.title = QStringLiteral("Song");
    s.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, slides}};
    Template t = tickerTemplate(style);
    if (!notice.isEmpty()) {
        TextRegion box{kNotice, QStringLiteral("Notice"), noticeStyle, {}, RegionSource::FixedText};
        box.style.frame = QRectF(0.1, 0.8, 0.8, 0.15);
        box.text = notice;
        t.regions << box;
    }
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

// A TextScroll with a clock that the test sets.
struct Ticker
{
    Ticker()
    {
        scroll.setClock([this] { return clock; });
    }

    std::optional<ScrollPass> pass(const char *layer = "content", const QString &region = QStringLiteral("main"))
    {
        const QVariantMap passes = scroll.passes(QLatin1String(layer));
        return passes.contains(region) ? std::optional(passes.value(region).value<ScrollPass>()) : std::nullopt;
    }
    std::optional<double> noticeStart()
    {
        const auto notice = pass("content", kNotice);
        return notice ? std::optional(notice->startedAt) : std::nullopt;
    }
    double phase(const char *layer = "content") { return pass(layer).value_or(ScrollPass{0, -1}).phaseAt(double(clock)); }

    qint64 clock = 1'000'000;
    LiveState live;
    TextScroll scroll{&live};
};

} // namespace

// Text that scrolls through its box as one line (#599).
class TextScrollTest : public QObject, private OutputHarness
{
    Q_OBJECT

private slots:
    void cleanup() { closeOutputs(); }

    void theLineHoldsEveryTypedLineWithSomethingToSee_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("line");
        QTest::newRow("one line") << "Lunch at noon" << "Lunch at noon";
        QTest::newRow("two lines") << "Lunch\nChoir" << "Lunch|Choir";
        QTest::newRow("empty lines") << "\nLunch\n\n \t \nChoir\n" << "Lunch|Choir";
        QTest::newRow("spaces around a line") << "  Lunch \n Choir" << "Lunch|Choir";
        QTest::newRow("QML's line break") << "Lunch\u2028Choir" << "Lunch|Choir";
    }

    void theLineHoldsEveryTypedLineWithSomethingToSee()
    {
        QFETCH(QString, text);
        static const QRegularExpression gap(QStringLiteral(" {4,}"));
        QTEST(scrollLine(region(text, tickerBox()), kWide).text.replace(gap, "|"), "line");
    }

    // A font can draw an em space much narrower than an em, as Helvetica Neue does.
    void theGapBetweenLinesIsThreeEmsWide_data()
    {
        QTest::addColumn<QString>("family");
        QTest::addColumn<double>("spacing");
        QTest::newRow("Helvetica Neue") << "Helvetica Neue" << 0.0;
        QTest::newRow("Georgia") << "Georgia" << 0.0;
        QTest::newRow("monospaced") << "Menlo" << 0.0;
        QTest::newRow("letters close together") << "Helvetica Neue" << -0.15;
        QTest::newRow("letters far apart") << "Helvetica Neue" << 0.5;
    }

    void theGapBetweenLinesIsThreeEmsWide()
    {
        QFETCH(QString, family);
        RegionStyle style = tickerBox();
        QFETCH(double, spacing);
        style.fontFamily = family;
        style.letterSpacing = spacing;
        const ScrollLine line = scrollLine(region("Lunch\nChoir", style), kWide);
        const QFontMetricsF metrics(RegionLayout(style, kWide).font(line.pixelSize));
        const double gap = (metrics.horizontalAdvance(line.text) - metrics.horizontalAdvance("Lunch")
                            - metrics.horizontalAdvance("Choir")) / line.pixelSize;
        QVERIFY2(gap > 2.9 && gap < 3.7, qPrintable(QString::number(gap)));
        QCOMPARE(scrollLine(region("Lunch\nChoir", style), QSizeF(320, 180)).text, line.text);   // in every view
    }

    void onlyPlainTextWithSomethingToSeeScrolls()
    {
        QVERIFY(region("Lunch", tickerBox()).scrolls());
        QVERIFY(region("Lunch", tickerBox(ScrollDirection::Right)).scrolls());
        QVERIFY(!region("Lunch").scrolls());
        QVERIFY(!region("", tickerBox()).scrolls());
        QVERIFY(!region(" \n\t\n", tickerBox()).scrolls());
        QVERIFY(!region("Lunch", tickerBox(), /*styled=*/true).scrolls());
        QCOMPARE(scrollPassMs(region("Lunch"), kWide), 0.0);
        QCOMPARE(scrollPassMs(region("Lunch", tickerBox()), {}), 0.0);
    }

    // Neither the width of the box nor the style's smallest size changes the size of the line.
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
        // The speed is a share of the output's width, so the text crosses the box in 4 s on any output.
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

        // When scrolling is turned off and on again, the text starts from the beginning.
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

    // A notice that a template puts on every slide keeps scrolling while the lyrics change (#599).
    void aBoxWithTheSameTextOnTheNextSlideKeepsItsPlace()
    {
        Ticker t;
        t.live.show(overNotice({"One", "Two", "Three"}, "Lunch"), 0);
        for (int slide = 0; slide < 3; ++slide) {
            QCOMPARE(t.noticeStart(), 1'000'000.0);
            t.clock += 700;
            t.live.next();
        }
        // Another item with the same notice also keeps the phase. A different notice starts from the beginning.
        t.live.show(overNotice({"Four"}, "Lunch"), 0);
        QCOMPARE(t.noticeStart(), 1'000'000.0);
        t.live.show(overNotice({"Four"}, "Choir"), 0);
        QCOMPARE(t.noticeStart(), double(t.clock));
    }

    void onlyTheBoxWithOtherTextStartsAgain()
    {
        Ticker t;
        t.live.show(overNotice({"One", "Two"}, "Lunch", tickerBox()), 0);
        t.clock += 700;
        t.live.next();
        QCOMPARE(t.pass()->startedAt, 1'000'700.0);
        QCOMPARE(t.noticeStart(), 1'000'000.0);
    }

    void aSlideWithoutTheNoticeOrAClearStartsItAgain()
    {
        Ticker t;
        t.live.show(overNotice({"One", "Two"}, "Lunch"), 0);
        t.clock += 700;
        t.live.show(overNotice({"Three"}, {}), 0);
        QVERIFY(!t.noticeStart());
        t.live.show(overNotice({"One", "Two"}, "Lunch"), 0);
        QCOMPARE(t.noticeStart(), 1'000'700.0);
        t.clock += 700;
        t.live.clearText();
        QVERIFY(!t.noticeStart());
        t.live.next();
        QCOMPARE(t.noticeStart(), 1'001'400.0);
        // The text also starts from the beginning if the box doesn't scroll on the slide in between.
        t.live.show(overNotice({"Three"}, "Lunch", lyricBox(), lyricBox()), 0);
        t.clock += 700;
        t.live.show(overNotice({"One"}, "Lunch"), 0);
        QCOMPARE(t.noticeStart(), 1'002'100.0);
    }

    void aLowerThirdWithTheSameTextKeepsItsPlace()
    {
        Ticker t;
        t.live.show(lowerThird("Lunch"), 0);
        t.clock += 700;
        t.live.show(lowerThird("Lunch"), 0);
        QCOMPARE(t.pass("lowerThird")->startedAt, 1'000'000.0);
        t.live.show(lowerThird("Choir"), 0);
        QCOMPARE(t.pass("lowerThird")->startedAt, 1'000'700.0);
    }

    // The crash journal doesn't store a start time for the text.
    void aRecoveredSlideStartsAgain()
    {
        Ticker t;
        t.clock += 4000;
        QVERIFY(t.live.restore(notices({"Lunch", "Choir"}), 1, false));
        QCOMPARE(t.pass()->startedAt, 1'004'000.0);
    }

    // A media item doesn't change the text layer, and a lower third has its own layer.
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

    // A view can receive LiveState.changed() before TextScroll does.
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

    // The live line moves by the shared clock, in either direction.
    void theLineMovesThroughItsBox_data()
    {
        QTest::addColumn<ScrollDirection>("direction");
        QTest::newRow("left") << ScrollDirection::Left;
        QTest::newRow("right") << ScrollDirection::Right;
    }

    void theLineMovesThroughItsBox()
    {
        QFETCH(ScrollDirection, direction);
        startLive();
        QQuickWindow *w = output("audience");
        m_live->show(notices({"Lunch at noon"}, plainTicker(direction)), 0);
        const double ms = livePass().ms;
        for (const double phase : {0.1, 0.35, 0.6, 0.9}) {
            goToPhase(phase);
            const auto place = [&] {
                const QQuickItem *line = lineIn(w);
                const double box = line->parentItem()->width();
                const double done = (direction == ScrollDirection::Left ? box - line->x() : line->x() + line->width())
                                    / (box + line->width());
                return done;
            };
            QTRY_VERIFY2(qAbs(place() - livePass().phaseAt(clockNow())) < 100 / ms, qPrintable(QString::number(place())));
        }
    }

    // The box clips the line at its padding, also when the box is turned or mirrored. Nothing is drawn outside the box.
    void theBoxClipsTheLine_data()
    {
        QTest::addColumn<double>("rotation");
        QTest::addColumn<bool>("flipped");
        QTest::newRow("upright") << 0.0 << false;
        QTest::newRow("turned a quarter") << 90.0 << false;
        QTest::newRow("turned") << 30.0 << false;
        QTest::newRow("mirrored") << 0.0 << true;
    }

    void theBoxClipsTheLine()
    {
        QFETCH(double, rotation);
        QFETCH(bool, flipped);
        startLive();
        QQuickWindow *w = output("audience");
        RegionStyle style = plainTicker();
        style.rotation = rotation;
        style.flipH = flipped;
        style.boxStroke = {true, QStringLiteral("#000000"), 0.001};   // so the padding applies
        style.fill.padding = 0.02;
        m_live->show(notices({QStringLiteral("HHHH ").repeated(20)}, style), 0);
        goToPhase(0.5);   // the text is wider than the box, so it fills it
        QTRY_VERIFY(!litPixels(w->grabWindow()).isEmpty());
        const QImage shot = w->grabWindow();
        const QRectF frame(0.3 * 1920, 0.3 * 1080, 0.4 * 1920, 0.2 * 1080);
        const QRectF inside = frame.adjusted(22, 22, -22, -22);
        QTransform upright;
        upright.translate(frame.center().x(), frame.center().y());
        upright.rotate(-rotation);
        upright.translate(-frame.center().x(), -frame.center().y());
        double left = 1e9, right = 0;
        for (int y = 0; y < shot.height(); ++y) {
            for (int x = 0; x < shot.width(); ++x) {
                if (qGray(shot.pixel(x, y)) < 100)
                    continue;
                const QPointF p = upright.map(QPointF(x + 0.5, y + 0.5));
                QVERIFY2(inside.adjusted(-1.5, -1.5, 1.5, 1.5).contains(p), qPrintable(QStringLiteral("%1, %2").arg(x).arg(y)));
                left = std::min(left, p.x());
                right = std::max(right, p.x());
            }
        }
        // The line reaches both sides, to within the width of a space.
        QVERIFY2(left - inside.left() < 60 && inside.right() - right < 60, qPrintable(QStringLiteral("%1 %2").arg(left).arg(right)));
    }

    // Views of different sizes show the same phase, and so does a view that opens later.
    void everyLiveViewShowsTheSamePlace()
    {
        startLive();
        QQuickWindow *wide = output("audience");
        m_live->show(notices({"Lunch at noon"}, plainTicker()), 0);
        m_shift += 10 * 60 * 1000;   // ten minutes later
        QQuickWindow *small = output("livestream");
        livestreamLook()->setProperty("showsLyrics", true);
        small->resize(640, 480);
        const double ms = livePass().ms;
        QTRY_VERIFY(lineIn(small));
        QTRY_VERIFY2(qAbs(phaseIn(wide) - phaseIn(small)) < 60 / ms, qPrintable(QStringLiteral("%1 %2").arg(phaseIn(wide)).arg(phaseIn(small))));
        QTRY_VERIFY(qAbs(phaseIn(wide) - livePass().phaseAt(clockNow())) < 100 / ms);
    }

    // The outgoing slide's text keeps moving on its own time, and the next slide's text starts at the beginning.
    void aSlideGoingOutKeepsItsPlace_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("fade") << TransitionKind::Fade;
        QTest::newRow("dip") << TransitionKind::Dip;
        QTest::newRow("push") << TransitionKind::Push;
    }

    void aSlideGoingOutKeepsItsPlace()
    {
        QFETCH(TransitionKind, kind);
        startLive();
        QQuickWindow *w = output("audience");
        m_live->show(notices({"Lunch at noon", "Choir at one"}, plainTicker()), 0);
        goToPhase(0.4);
        QTRY_VERIFY(qAbs(phaseIn(w) - 0.4) < 0.1);
        m_live->setOperatorTransition(LiveState::Layer::Content, Transition{kind, kLongFadeMs});
        const ScrollPass before = livePass();
        const bool wasA = lyricsLayer(w)->property("showingA").toBool();
        m_live->next();
        QQuickItem *out = findItem(w, wasA ? "lyricsA" : "lyricsB");
        QCOMPARE(out->property("text").toString(), QStringLiteral("Lunch at noon"));
        QTRY_VERIFY2(isInStep(out, before), qPrintable(QString::number(phaseOf(out))));
        const double phase = phaseOf(out);
        QTRY_VERIFY(phaseOf(out) > phase);
        // A dip hides the next line until the first one is out.
        QTRY_VERIFY(phaseIn(w) > 0);
        QVERIFY(phaseIn(w) < 0.3);
    }

    // This test compares pixels. The notice under changing lyrics doesn't jump, and in a fade both layers draw it in the
    // same place.
    void aNoticeRunsOnThroughAChange_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("cut") << TransitionKind::Cut;
        QTest::newRow("fade") << TransitionKind::Fade;
    }

    void aNoticeRunsOnThroughAChange()
    {
        QFETCH(TransitionKind, kind);
        startLive();
        QQuickWindow *w = output("audience");
        m_live->show(overNotice({"One", "Two"}, "Lunch", plainBox(), plainTicker()), 0);
        const ScrollPass pass = m_scroll->passes("content").value(kNotice).value<ScrollPass>();
        m_shift += qint64(pass.ms / 2);
        const auto notice = [&] { return litPixels(w->grabWindow().copy(0, 864, 1920, 216)); };
        QTRY_VERIFY(!notice().isEmpty());
        m_live->setOperatorTransition(LiveState::Layer::Content, Transition{kind, kLongFadeMs});
        // A picture shows the text's place at some moment between the start of the wait before it and its end. A slow
        // runner makes that span longer.
        struct Shot {
            double from, to;
            QRect lit;
        };
        QElapsedTimer clock;
        clock.start();
        const auto shoot = [&](double from) {
            const QRect lit = notice();
            return Shot{from, double(clock.elapsed()), lit};
        };
        QTest::qWait(200);
        const Shot before = shoot(0);
        double from = before.from;
        m_live->next();
        for (int shot = 0; shot < 5; ++shot) {
            const Shot after = shoot(from);
            // The notice moves 38 px to the left each second. The margin is a tenth of a second.
            const double moved = before.lit.left() - after.lit.left();
            const double least = (after.from - before.to) / 1000 * 0.02 * 1920 - 4;
            const double most = (after.to - before.from) / 1000 * 0.02 * 1920 + 4;
            QVERIFY2(moved > least && moved < most, qPrintable(QStringLiteral("%1, not %2 to %3").arg(moved).arg(least).arg(most)));
            QVERIFY2(qAbs(after.lit.width() - before.lit.width()) <= 3,
                     qPrintable(QStringLiteral("%1 for %2").arg(after.lit.width()).arg(before.lit.width())));
            from = double(clock.elapsed());
            QTest::qWait(60);
        }
    }

    // A push moves both slides across the output, and the notice keeps its place in the path on both.
    void aNoticeInAPushKeepsItsPlace()
    {
        startLive();
        QQuickWindow *w = output("audience");
        m_live->show(overNotice({"One", "Two"}, "Lunch", plainBox(), plainTicker()), 0);
        const auto pass = [&] { return m_scroll->passes("content").value(kNotice).value<ScrollPass>(); };
        const ScrollPass before = pass();
        m_shift += qint64(before.ms / 2);
        QTRY_VERIFY(isInStep(findItem(w, "lyricsB_notice"), before));
        m_live->setOperatorTransition(LiveState::Layer::Content, Transition{TransitionKind::Push, kLongFadeMs});
        m_live->next();
        QCOMPARE(pass(), before);
        QQuickItem *out = findItem(w, "lyricsB_notice");
        QQuickItem *in = findItem(w, "lyricsA_notice");
        QVERIFY(out && in);
        const QQuickItem *layer = findItem(w, "lyricsALayer");
        QTRY_VERIFY(layer->x() < 1900);
        QVERIFY(layer->x() > 0);   // the push is under way
        QCOMPARE(phaseOf(in), phaseOf(out));
        QTRY_VERIFY(isInStep(in, before));
        QTRY_COMPARE_WITH_TIMEOUT(layer->x(), 0.0, 3 * kLongFadeMs);
        QTRY_VERIFY(isInStep(in, before));
    }

    // Text that nobody sees asks for no frames. When it's uncovered, its first frame shows it at the right place.
    void hiddenTextStopsAndComesBackInStep_data()
    {
        QTest::addColumn<QString>("role");
        QTest::addColumn<QString>("hiding");
        QTest::addColumn<bool>("shadowedMirror");
        for (const char *role : {"audience", "livestream", "stage"}) {
            for (const char *hiding : {"black", "logo", "off", "test pattern", "hidden window"})
                QTest::addRow("%s, %s", role, hiding) << role << hiding << false;
        }
        QTest::newRow("stage, the audience is off") << "stage" << "audience off" << false;
        // The shadow effect draws the whole mirror then, and hides the mirror itself.
        for (const char *hiding : {"black", "logo", "off", "test pattern", "hidden window", "audience off"})
            QTest::addRow("stage, a mirror with a shadow, %s", hiding) << "stage" << hiding << true;
    }

    void hiddenTextStopsAndComesBackInStep()
    {
        QFETCH(QString, role);
        QFETCH(QString, hiding);
        QFETCH(bool, shadowedMirror);
        startLive();
        openLibrary();
        if (role == "stage")
            chooseMirrorStage(shadowedMirror);
        if (role == "livestream")
            livestreamLook()->setShowsLyrics(true);
        QQuickWindow *w = output(role);
        m_live->show(notices({"Lunch at noon"}, plainTicker()), 0);
        m_shift += 3000;
        // The stage's mirror is an audience view, so its lines have the same names. It's built again when its window shows.
        const auto line = [&] {
            for (const char *name : {"lyricsA", "lyricsB"}) {
                QQuickItem *found = findItem(w, name);
                if (found && found->property("text").toString() == "Lunch at noon")
                    return found;
            }
            return static_cast<QQuickItem *>(nullptr);
        };
        QTRY_VERIFY(isInStep(line(), livePass()));
        QVERIFY(textChanging(w));

        const auto hide = [&](bool on) {
            auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
            if (hiding == "black") {
                m_live->goToBlack();
            } else if (hiding == "logo") {
                m_live->goToLogo();
            } else if (hiding == "off") {
                outputs->setTurnedOff(role, on);
            } else if (hiding == "audience off") {
                outputs->setTurnedOff("audience", on);
            } else if (hiding == "test pattern") {
                m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern")->choose(on ? TestPattern::White : TestPattern::None, role);
            } else {
                w->setVisible(!on);
            }
        };
        m_live->setMediaCheck([](const QUuid &) { return MediaCheck{MediaStatus::Ok, "/logo.png"}; });
        m_live->setLogo(QUuid::createUuid());
        hide(true);
        QVERIFY(!textChanging(w));
        if (hiding != "hidden window") {
            QTest::qWait(100);
            QSignalSpy frames(w, &QQuickWindow::frameSwapped);
            QTest::qWait(250);
            QVERIFY2(frames.size() <= 1, qPrintable(QString::number(frames.size())));
        }
        m_shift += 4000;

        const qint64 from = clockNow();
        hide(false);
        QVERIFY(textChanging(w));
        QVERIFY(line());
        const double phase = phaseOf(line());   // before any frame is drawn
        const ScrollPass pass = livePass();
        QVERIFY2(phase > pass.phaseAt(from) - 1e-6 && phase < pass.phaseAt(clockNow()) + 1e-6, qPrintable(QString::number(phase)));
    }

    // The audience moves to a display of another shape while something covers the text.
    void aCoveredViewHearsAboutANewShape()
    {
        startLive();
        QQuickWindow *w = output("audience");
        m_live->show(notices({"Lunch at noon", "Choir at one"}, plainTicker()), 0);
        m_shift += 3000;
        QTRY_VERIFY(isInStep(lineIn(w), livePass()));
        auto *pattern = m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
        pattern->choose(TestPattern::White, "audience");
        const double ms = livePass().ms;
        m_scroll->setOutputAspect(4.0 / 3);
        QVERIFY(livePass().ms > ms * 1.02);
        m_shift += 60'000;   // so that the old length would give another place
        const qint64 from = clockNow();
        pattern->choose(TestPattern::None, "audience");
        const double phase = phaseIn(w);
        QVERIFY2(phase > livePass().phaseAt(from) - 1e-6 && phase < livePass().phaseAt(clockNow()) + 1e-6,
                 qPrintable(QString::number(phase)));
    }

    // Text that doesn't scroll has nothing to hear from TextScroll, also right after text that did.
    void onlyScrollingTextListensToTextScroll()
    {
        startLive();
        QQuickWindow *w = output("audience");
        const auto listeners = [&] {
            int count = 0;
            for (const QObject *o : w->findChildren<QObject *>())
                count += o->inherits("QQmlConnections") && o->property("target").value<QObject *>() == m_scroll;
            return count;
        };
        m_live->show(notices({"Lunch"}, plainBox()), 0);
        QCOMPARE(listeners(), 0);
        m_live->show(notices({"Choir"}, plainTicker()), 0);
        QCOMPARE(listeners(), 1);
        m_live->show(notices({"Lunch"}, plainBox()), 0);
        QCOMPARE(listeners(), 0);
    }

    void aCutShowsOnlyTheNextLine()
    {
        startLive();
        QQuickWindow *w = output("audience");
        m_live->show(notices({"Lunch at noon", "Choir at one"}, plainTicker()), 0);
        goToPhase(0.4);
        QTRY_VERIFY(qAbs(phaseIn(w) - 0.4) < 0.1);
        m_live->next();
        QCOMPARE(lineIn(w)->property("text").toString(), QStringLiteral("Choir at one"));
        QVERIFY(phaseIn(w) < 0.1);
        m_live->clearText();
        QTRY_VERIFY(litPixels(w->grabWindow()).isEmpty());
        QVERIFY(!textChanging(w));
        m_shift += 2000;
        m_live->goToSlide(1);
        QVERIFY(lineIn(w));
        QVERIFY(phaseIn(w) < 0.1);
    }

    // A new style changes the line without moving it back to the start.
    void aRestyleDoesntMoveTheLine()
    {
        startLive();
        QQuickWindow *w = output("audience");
        const QUuid song = QUuid::createUuid();
        m_live->show(notices({"Lunch at noon"}, plainTicker(), song), 0);
        goToPhase(0.4);
        QTRY_VERIFY(qAbs(phaseIn(w) - 0.4) < 0.1);
        RegionStyle fast = plainTicker(ScrollDirection::Left, 0.04);
        fast.color = QStringLiteral("#00ff00");
        QVERIFY(m_live->update(notices({"Lunch at noon"}, fast, song)));
        QVERIFY(qAbs(phaseIn(w) - 0.4) < 0.1);
        QCOMPARE(lineIn(w)->property("color").value<QColor>(), QColor(0, 255, 0));
        QVERIFY(m_live->update(notices({"Lunch at noon"}, plainBox(), song)));
        QCOMPARE(shownLyrics(w), QStringLiteral("Lunch at noon"));
        QVERIFY(!textChanging(w));
    }

    // The statistics expect every frame while text scrolls (#425). The shadow effect draws text that has a shadow. The
    // text's own item is then hidden, but the text still counts as moving. The offscreen renderer can't draw that effect.
    void theTextMovesWithAShadow()
    {
        startLive();
        QQuickWindow *w = output("audience");
        m_live->show(notices({"Lunch at noon"}, plainBox()), 0);
        QVERIFY(!textChanging(w));
        RegionStyle style = plainTicker();
        style.shadow.enabled = true;
        m_live->show(notices({"Choir at one"}, style), 0);
        QVERIFY(textChanging(w));
        QVERIFY(!lineIn(w)->isVisible());
        const double phase = phaseIn(w);
        QTRY_VERIFY(phaseIn(w) > phase);
    }

    void aLowerThirdScrollsOnItsOutputs()
    {
        startLive();
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        m_live->show(lowerThird("Lunch at noon"), 0);
        m_shift += 3000;
        QQuickItem *a = nullptr, *b = nullptr;
        QTRY_VERIFY((a = findItem(audience, "lowerThirdB")) && (b = findItem(livestream, "lowerThirdB")));
        QTRY_VERIFY(phaseOf(a) > 0.05 && qAbs(phaseOf(a) - phaseOf(b)) < 0.02);
        QVERIFY(textChanging(livestream));
        m_live->goToBlack();
        QVERIFY(!textChanging(livestream));
    }

    // A tile or a preview shows the line from its beginning, at the leading edge, and requests no frames.
    void aViewThatIsntLiveIsStill()
    {
        QQuickItem *line = drawnLine(region("Lunch at noon", plainTicker()));
        QVERIFY(line);
        QCOMPARE(line->x(), 0.0);
        QCOMPARE(line->property("text").toString(), QStringLiteral("Lunch at noon"));
        line = drawnLine(region("Lunch at noon", plainTicker(ScrollDirection::Right)));
        QCOMPARE(line->x() + line->width(), line->parentItem()->width());
        QVERIFY(!m_still.lyrics()->property("changing").toBool());
        m_still.shot();
        QSignalSpy frames(m_still.lyrics()->window(), &QQuickWindow::frameSwapped);
        QTest::qWait(300);
        QVERIFY2(frames.size() <= 1, qPrintable(QString::number(frames.size())));
    }

    // The size and the width of the line that C++ calculates match the ones that the output draws.
    void theLineIsAsWideAsTheOutputsText()
    {
        RegionStyle style = plainTicker();
        style.letterSpacing = 0.1;
        style.capitalization = Capitalization::AllCaps;
        style.frame.setHeight(0.06);
        const ContentRegion notice = region("Lunch at noon\nChoir at one", style);
        const QQuickItem *line = drawnLine(notice);
        QVERIFY(line);
        QCOMPARE(line->property("font").value<QFont>().pixelSize(), scrollLine(notice, kWide).pixelSize);
        QVERIFY(line->implicitHeight() <= line->parentItem()->height());
        const double path = scrollPassMs(notice, kWide) / 1000 * 0.02 * 1920;
        QVERIFY2(qAbs(line->width() + line->parentItem()->width() - path) < 2, qPrintable(QStringLiteral("%1 %2").arg(line->width()).arg(path)));
    }

    // A fill that is set behind each line is drawn behind the whole box.
    void aLineFillFillsTheBox()
    {
        startLive();
        QQuickWindow *w = output("audience");
        RegionStyle style = plainTicker();
        style.fill = {true, QStringLiteral("#ffffff"), 1, 0, 0, true};
        style.color = QStringLiteral("#000000");
        m_live->show(notices({"Lunch"}, style), 0);
        QTRY_COMPARE(litPixels(w->grabWindow()), QRect(576, 324, 768, 216));
    }

private:
    static RegionStyle plainTicker(ScrollDirection direction = ScrollDirection::Left, double speed = 0.02)
    {
        RegionStyle style = tickerBox(direction, speed);
        style.shadow.enabled = false;
        style.outline.width = 0;
        return style;
    }

    // Starts the engine with a running clock. A test can advance the clock by raising m_shift.
    void startLive()
    {
        QVERIFY(startEngine());
        m_shift = 0;
        m_scroll = m_engine->singletonInstance<TextScroll *>("Visualis.Ui", "TextScroll");
        QVERIFY(m_scroll);
        m_scroll->setClock([this] { return clockNow(); });
    }
    qint64 clockNow() const { return awakeMs() + m_shift; }
    ScrollPass livePass() const { return m_scroll->passes("content").value("main").value<ScrollPass>(); }
    void goToPhase(double phase)
    {
        const ScrollPass pass = livePass();
        m_shift += qint64((phase - pass.phaseAt(double(clockNow()))) * pass.ms);
    }

    QQuickItem *lineIn(QQuickWindow *w)
    {
        QObject *layer = lyricsLayer(w);
        return layer ? findItem(w, layer->property("showingA").toBool() ? "lyricsA" : "lyricsB") : nullptr;
    }
    // Returns the phase at which a line that moves to the left is drawn.
    static double phaseOf(const QQuickItem *line)
    {
        const double box = line->parentItem()->width();
        return (box - line->x()) / (box + line->width());
    }
    double phaseIn(QQuickWindow *w) { return phaseOf(lineIn(w)); }
    // Whether `line` is drawn where `pass` has it now. The drawn place is from some moment during the wait, however long
    // a slow runner makes it.
    bool isInStep(const QQuickItem *line, const ScrollPass &pass) const
    {
        constexpr double kMarginMs = 100;
        const double from = pass.phaseAt(clockNow() - kMarginMs);
        QTest::qWait(30);
        return line && phaseOf(line) >= from && phaseOf(line) <= pass.phaseAt(clockNow() + kMarginMs);
    }

    // Shows a stage template that mirrors the audience on the whole stage output.
    void chooseMirrorStage(bool shadow)
    {
        Template stage;
        stage.id = QUuid::createUuid();
        stage.name = QStringLiteral("Mirror");
        stage.kind = TemplateKind::Stage;
        TextRegion mirror{QStringLiteral("mirror"), QStringLiteral("Mirror"), RegionStyle{}, {}};
        mirror.source = RegionSource::AudienceOutput;
        mirror.style.shadow.enabled = shadow;
        stage.regions = {mirror};
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(stage).ok);
        stageLayout()->choose(stage.id.toString(QUuid::WithoutBraces));
    }

    // Whether the statistics count the output's text as moving.
    static bool textChanging(QQuickWindow *w)
    {
        for (const char *name : {"audienceLyrics", "audienceLowerThird", "livestreamLyrics", "livestreamLowerThird"}) {
            QObject *layer = findItem(w, name);
            if (layer && layer->property("changing").toBool())
                return true;
        }
        return false;
    }

    // Returns the bounds of the light pixels.
    static QRect litPixels(const QImage &shot)
    {
        QRect bounds;
        for (int y = 0; y < shot.height(); ++y) {
            for (int x = 0; x < shot.width(); ++x) {
                if (qGray(shot.pixel(x, y)) >= 100)
                    bounds |= QRect(x, y, 1, 1);
            }
        }
        return bounds;
    }

    // Returns the line of a scrolling region in a still AudienceLyrics.
    QQuickItem *drawnLine(const ContentRegion &r)
    {
        m_still.drawnItem(r, kWide);
        const QLatin1String name(m_still.lyrics()->property("showingA").toBool() ? "lyricsA" : "lyricsB");
        return findItem(m_still.lyrics(), name);
    }

    AudienceText m_still;   // for views that aren't live
    TextScroll *m_scroll = nullptr;
    qint64 m_shift = 0;
};

QTEST_MAIN(TextScrollTest)
#include "tst_textscroll.moc"

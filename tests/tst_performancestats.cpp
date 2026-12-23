#include "background/backgroundplayer.h"
#include "background/backgroundsource.h"
#include "live/livestate.h"
#include "output/performancestats.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtTest>

using namespace visualis;

namespace {

constexpr qint64 kMs = 1'000'000;

// A video that decodes nothing. The test delivers its frames.
class FakeVideo : public BackgroundSource
{
public:
    void load(const QString &) override { QMetaObject::invokeMethod(this, &BackgroundSource::ready, Qt::QueuedConnection); }
    void stop() override {}
    bool paused() const override { return m_paused; }
    void setPaused(bool paused) override
    {
        m_paused = paused;
        emit transportChanged();
    }

private:
    bool m_paused = false;
};

// An output whose window is never shown, so the only frames are the test's. The test moves the time.
struct Output
{
    qint64 now = 5000 * kMs;
    bool exposed = true;
    LiveState live;
    BackgroundPlayer player{&live, [](MediaAsset::Kind) { return std::make_unique<FakeVideo>(); }};
    QQuickWindow window;
    QQuickItem picture{window.contentItem()};
    // As BackgroundView draws the player's two slots.
    QQuickItem slotA{&picture}, slotB{&picture};
    QVideoSink sinkA{&slotA}, sinkB{&slotB};
    std::unique_ptr<OutputMeter> meter;

    Output()
    {
        live.setMediaCheck([](const QUuid &) {
            MediaCheck c;
            c.status = MediaStatus::Ok;
            c.kind = MediaAsset::Kind::Video;
            c.path = "/synthetic/loop.mp4";
            return c;
        });
        picture.setSize({1280, 720});
        player.addOutput(&sinkA, &sinkB);
        turnOn();
    }
    void turnOn()
    {
        meter = std::make_unique<OutputMeter>(
            &picture, OutputMeter::Backend{[this] { return now; }, [this](const QQuickWindow &) { return exposed; },
                                           [] { return std::nullopt; }, &player});
    }
    void playVideo()
    {
        const QUuid id = QUuid::createUuid();
        QVERIFY(live.setBackground(BackgroundRef::media(id), {}));
        QTRY_COMPARE(player.showing().mediaAsset(), id);
    }
    void wait(int ms) { now += ms * kMs; }
    void draw()
    {
        emit window.beforeSynchronizing();
        emit window.afterSynchronizing();
        emit window.frameSwapped();
    }
    // Draws `count` frames, each one `ms` after the frame before it.
    void draw(int count, int ms)
    {
        for (int i = 0; i < count; ++i) {
            wait(ms);
            draw();
        }
    }
    void deliverVideoFrame()
    {
        QVideoFrame frame(QVideoFrameFormat({16, 16}, QVideoFrameFormat::Format_BGRA8888));
        frame.setStartTime(0);
        frame.setEndTime(40'000);
        (player.frontSlot() == 0 ? sinkA : sinkB).setVideoFrame(frame);
    }
    // Plays 25 frames of the video in a second.
    void drawVideo()
    {
        for (int i = 0; i < 25; ++i) {
            wait(40);
            deliverVideoFrame();
            draw();
        }
    }
    // The panel's text without the first line, which is about the display.
    QStringList numbers()
    {
        meter->read();
        return meter->lines().mid(1);
    }
};

FrameTally::Reading reading(int frames, double gap, int arrived = 0, int drawn = 0, double rate = 0)
{
    return {frames, gap, arrived, drawn, rate};
}

} // namespace

class PerformanceStatsTest : public QObject
{
    Q_OBJECT

private slots:
    void theyStartOff()
    {
        PerformanceStats stats;
        QSignalSpy changed(&stats, &PerformanceStats::onChanged);
        QVERIFY(!stats.on());
        stats.setOn(true);
        QVERIFY(stats.on());
        stats.setOn(true);
        QCOMPARE(changed.count(), 1);
        QVERIFY(!PerformanceStats().on());   // the next launch
    }

    void theTextForEachReading_data()
    {
        QTest::addColumn<FrameTally::Reading>("read");
        QTest::addColumn<bool>("video");
        QTest::addColumn<QStringList>("lines");

        QTest::newRow("still") << reading(0, 0) << false << QStringList{"Idle: nothing is changing"};
        QTest::newRow("a clock") << reading(1, 0) << false << QStringList{"1 frame drawn in the last second"};
        QTest::newRow("a fade") << reading(60, 16.7) << false
                                << QStringList{"60 frames drawn in the last second", "Longest gap: 17 ms"};
        QTest::newRow("a video") << reading(30, 33.4, 30, 30, 29.97) << true
                                 << QStringList{"30 frames drawn in the last second", "Longest gap: 33 ms",
                                                "Video at 29.97 fps: 30 frames arrived, 30 drawn"};
        QTest::newRow("a video that drops frames")
            << reading(24, 80, 30, 24, 30) << true
            << QStringList{"24 frames drawn in the last second", "Longest gap: 80 ms",
                           "Video at 30 fps: 30 frames arrived, 24 drawn, 6 dropped"};
        QTest::newRow("a stalled video") << reading(0, 1600, 0, 0, 30) << true
                                         << QStringList{"0 frames drawn in the last second", "Longest gap: 1600 ms",
                                                        "Video at 30 fps: 0 frames arrived, 0 drawn"};
        QTest::newRow("a video with no rate") << reading(1, 0, 1, 1) << true
                                              << QStringList{"1 frame drawn in the last second",
                                                             "Video: 1 frame arrived, 1 drawn"};
    }

    void theTextForEachReading()
    {
        QFETCH(FrameTally::Reading, read);
        QFETCH(bool, video);
        QTEST(performanceLines({1920, 1080}, 59.94, read, video, {}).mid(1), "lines");
    }

    void theFirstLineIsTheResolutionAndTheRefreshRate()
    {
        const auto first = [](double hz) { return performanceLines({1920, 1080}, hz, {}, false, {}).constFirst(); };
        QCOMPARE(first(60), QStringLiteral("1920 × 1080 at 60 Hz"));
        QCOMPARE(first(59.94), QStringLiteral("1920 × 1080 at 59.94 Hz"));
        QCOMPARE(first(0), QStringLiteral("1920 × 1080"));
    }

    // The outputs share the GPU, so the number is for the whole app.
    void videoMemoryIsTheLastLineWhereTheSystemSays()
    {
        const auto last = [](std::optional<quint64> bytes, bool video) {
            return performanceLines({1920, 1080}, 60, reading(30, 33, 30, 30, 30), video, bytes).constLast();
        };
        const QString expected = QStringLiteral("Video memory: 312 MB for all of Visualis");
        QCOMPARE(last(312'400'000, true), expected);
        QCOMPARE(last(312'400'000, false), expected);
        QCOMPARE(performanceLines({1920, 1080}, 60, {}, false, 312'400'000).constLast(), expected);   // idle
        QCOMPARE(last({}, false), QStringLiteral("Longest gap: 33 ms"));
    }

    void itMeasuresTheWindowThatDrawsThePicture()
    {
        Output o;
        QVERIFY(o.meter->lines().constFirst().startsWith("1280 × 720"));
        QCOMPARE(o.meter->lines().constLast(), QStringLiteral("Measuring…"));
        o.wait(1000);
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
        o.draw();   // the panel's new text
        o.draw(50, 20);
        QCOMPARE(o.numbers(), (QStringList{"50 frames drawn in the last second", "Longest gap: 20 ms"}));
    }

    // Each change of the text draws a frame. On a still slide, that would keep it from ever being idle.
    void thePanelsOwnFramesAreNotCounted()
    {
        Output o;
        o.draw(1, 16);   // the panel appears
        o.wait(984);
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
        o.draw(1, 16);   // its text changed
        o.wait(984);
        QSignalSpy changed(o.meter.get(), &OutputMeter::linesChanged);
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
        QCOMPARE(changed.count(), 0);
        o.draw(1, 500);   // the text stayed the same, so this is a slide
        o.wait(500);
        QCOMPARE(o.numbers(), QStringList{"1 frame drawn in the last second"});
    }

    void aVideoHasItsOwnNumbers()
    {
        Output o;
        o.playVideo();
        o.drawVideo();
        QCOMPARE(o.numbers().constLast(), QStringLiteral("Video at 25 fps: 25 frames arrived, 25 drawn"));
        for (int i = 0; i < 20; ++i) {   // every fifth frame replaces one that wasn't drawn
            o.wait(50);
            if (i % 4 == 0)
                o.deliverVideoFrame();
            o.deliverVideoFrame();
            o.draw();
        }
        QCOMPARE(o.numbers(), (QStringList{"20 frames drawn in the last second", "Longest gap: 50 ms",
                                           "Video at 25 fps: 25 frames arrived, 20 drawn, 5 dropped"}));
    }

    // A paused video holds its frame, so it's as still as a slide. The pause isn't a gap afterwards.
    void aPausedVideoIsIdle()
    {
        Output o;
        o.playVideo();
        o.drawVideo();
        o.numbers();
        QVERIFY(o.live.toggleBackgroundPaused());
        o.wait(1000);
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
        o.wait(5000);
        o.live.toggleBackgroundPaused();
        o.drawVideo();
        QCOMPARE(o.numbers().at(1), QStringLiteral("Longest gap: 40 ms"));
    }

    // A cleared video plays on where nobody sees it.
    void aClearedVideoHasNoNumbers()
    {
        Output o;
        o.playVideo();
        o.drawVideo();
        o.live.clearBackground();
        QTRY_VERIFY(!o.player.videoMoving());
        for (int i = 0; i < 25; ++i)
            o.deliverVideoFrame();
        o.wait(1000);
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
    }

    // The livestream draws no video, and neither does a stage without a picture box.
    void aVideoOnAnotherOutputHasNoNumbersHere()
    {
        Output o;
        QQuickItem elsewhere;
        o.slotA.setParentItem(&elsewhere);
        o.slotB.setParentItem(&elsewhere);
        o.playVideo();
        o.wait(1000);
        o.deliverVideoFrame();
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
    }

    // The time an output takes to move to another display isn't a gap.
    void aDisplayChangeStartsOver()
    {
        Output o;
        o.playVideo();
        o.drawVideo();
        o.wait(3000);
        QScreen *other = QGuiApplication::screens().at(1);
        QVERIFY(o.window.screen() != other);
        o.window.setScreen(other);
        o.drawVideo();
        QCOMPARE(o.numbers(), (QStringList{"25 frames drawn in the last second", "Longest gap: 40 ms",
                                           "Video at 25 fps: 25 frames arrived, 25 drawn"}));
    }

    // macOS stops drawing a covered window, and a window on a display that sleeps.
    void aWindowThatIsNotExposedStartsOverWhenItsBack()
    {
        Output o;
        o.playVideo();
        o.drawVideo();
        o.exposed = false;
        for (int i = 0; i < 100; ++i)
            o.deliverVideoFrame();
        o.wait(4000);
        o.meter->read();
        o.exposed = true;
        o.meter->read();
        o.drawVideo();
        QCOMPARE(o.numbers(), (QStringList{"25 frames drawn in the last second", "Longest gap: 40 ms",
                                           "Video at 25 fps: 25 frames arrived, 25 drawn"}));
    }

    void turningThemOffAndOnStartsOver()
    {
        Output o;
        o.draw(50, 20);
        o.meter.reset();
        o.draw(50, 20);
        o.turnOn();
        QCOMPARE(o.meter->lines().constLast(), QStringLiteral("Measuring…"));
        o.wait(1000);
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
    }
};

QTEST_MAIN(PerformanceStatsTest)
#include "tst_performancestats.moc"

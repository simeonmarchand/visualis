#include "fakevideo.h"
#include "background/backgroundplayer.h"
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

// An output whose window is never shown, so the test draws the only frames. The test also sets the
// time.
struct Output
{
    qint64 now = 5000 * kMs;
    bool exposed = true;
    LiveState live;
    BackgroundPlayer player{&live, [](MediaAsset::Kind) { return std::make_unique<FakeVideo>(); }};
    QQuickWindow window;
    QQuickItem picture{window.contentItem()};
    QQuickItem background{&picture};   // as BackgroundView
    QVideoSink sinkA, sinkB;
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
        player.addOutput(&background, &sinkA, &sinkB);
        turnOn();
    }
    void turnOn()
    {
        meter = std::make_unique<OutputMeter>(
            &picture, &player,
            OutputMeter::Backend{[this] { return now; }, [this](const QQuickWindow &) { return exposed; },
                                 [] { return std::nullopt; }});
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
    // Returns the panel's text without the first line, which is about the display.
    QStringList numbers()
    {
        meter->read();
        return meter->lines().mid(1);
    }
};

using Video = std::optional<VideoTally::Reading>;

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
        QTest::addColumn<FrameTally::Reading>("frames");
        QTest::addColumn<Video>("video");
        QTest::addColumn<QStringList>("lines");
        using Frames = FrameTally::Reading;

        QTest::newRow("still") << Frames{0, 0} << Video() << QStringList{"Idle: nothing is changing"};
        QTest::newRow("a clock") << Frames{1, 0} << Video() << QStringList{"1 frame drawn in the last second"};
        QTest::newRow("a fade") << Frames{60, 16.7} << Video()
                                << QStringList{"60 frames drawn in the last second", "Longest gap: 17 ms"};
        QTest::newRow("a stalled fade") << Frames{0, 900} << Video()
                                        << QStringList{"0 frames drawn in the last second", "Longest gap: 900 ms"};
        QTest::newRow("a video") << Frames{30, 33.4} << Video({30, 30, 0, 29.97})
                                 << QStringList{"30 frames drawn in the last second", "Longest gap: 33 ms",
                                                "Video at 29.97 fps: 30 frames arrived, 30 drawn"};
        QTest::newRow("a video that drops frames")
            << Frames{24, 80} << Video({30, 24, 6, 30})
            << QStringList{"24 frames drawn in the last second", "Longest gap: 80 ms",
                           "Video at 30 fps: 30 frames arrived, 24 drawn, 6 dropped"};
        QTest::newRow("a stalled video") << Frames{0, 1600} << Video({0, 0, 0, 30})
                                         << QStringList{"0 frames drawn in the last second", "Longest gap: 1600 ms",
                                                        "Video at 30 fps: 0 frames arrived, 0 drawn"};
        QTest::newRow("a stalled output") << Frames{0, 1000} << Video({30, 0, 0, 30})
                                          << QStringList{"0 frames drawn in the last second", "Longest gap: 1000 ms",
                                                         "Video at 30 fps: 30 frames arrived, 0 drawn"};
        QTest::newRow("a video with no rate")
            << Frames{1, 0} << Video({1, 1, 0, 0})
            << QStringList{"1 frame drawn in the last second", "Video: 1 frame arrived, 1 drawn"};
    }

    void theTextForEachReading()
    {
        QFETCH(FrameTally::Reading, frames);
        QFETCH(Video, video);
        QTEST(performanceLines({1920, 1080}, 59.94, frames, video, {}).mid(1), "lines");
    }

    void theFirstLineIsTheResolutionAndTheRefreshRate()
    {
        const auto first = [](double hz) { return performanceLines({1920, 1080}, hz, {}, {}, {}).constFirst(); };
        QCOMPARE(first(60), QStringLiteral("1920 × 1080 at 60 Hz"));
        QCOMPARE(first(59.94), QStringLiteral("1920 × 1080 at 59.94 Hz"));
        QCOMPARE(first(0), QStringLiteral("1920 × 1080"));
    }

    // The outputs share the GPU, so the number is for the whole app.
    void videoMemoryIsTheLastLineWhereTheSystemSays()
    {
        const auto last = [](const Video &video, std::optional<quint64> bytes) {
            return performanceLines({1920, 1080}, 60, {30, 33}, video, bytes).constLast();
        };
        const QString expected = QStringLiteral("Video memory: 312 MB for all of Visualis");
        QCOMPARE(last(Video({30, 30, 0, 30}), 312'400'000), expected);
        QCOMPARE(last({}, 312'400'000), expected);
        QCOMPARE(performanceLines({1920, 1080}, 60, {}, {}, 312'400'000).constLast(), expected);   // idle
        QCOMPARE(last({}, {}), QStringLiteral("Longest gap: 33 ms"));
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
        QCOMPARE(o.numbers(), QStringList{"50 frames drawn in the last second"});
    }

    // While the text fades, a late frame is a gap. After the fade, the output is still.
    void aHitchInATextFadeIsAGap()
    {
        Output o;
        o.meter->setTextChanging(true);
        o.draw(10, 20);
        o.wait(400);
        o.draw(10, 20);
        o.meter->setTextChanging(false);
        o.wait(180);
        QCOMPARE(o.numbers(), (QStringList{"20 frames drawn in the last second", "Longest gap: 420 ms"}));
        o.draw();   // the panel's new text
        o.draw(1, 700);
        o.wait(300);
        QCOMPARE(o.numbers(), QStringList{"1 frame drawn in the last second"});
    }

    void clearingTheBackgroundWithAFadeIsMeasured()
    {
        Output o;
        o.playVideo();
        o.live.setOperatorTransition(LiveState::Layer::Background, Transition{TransitionKind::Fade, 60'000});
        o.live.clearBackground();
        QVERIFY(o.player.animatesIn(&o.picture));
        o.wait(1000);
        o.live.setOperatorTransition(LiveState::Layer::Background, std::nullopt);
        o.live.showBackground();
        QVERIFY(!o.player.animatesIn(&o.picture));
        QCOMPARE(o.numbers().at(1), QStringLiteral("Longest gap: 1000 ms"));
    }

    // Each change of the panel's text draws a frame. On a still slide, those frames would keep the
    // output from ever being idle.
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

    // Two decoders run while one video fades into the next, so a hitch is likely then.
    void aHitchWhileOneVideoFadesIntoTheNextIsAGap()
    {
        Output o;
        o.playVideo();
        o.drawVideo();
        o.numbers();
        const QUuid next = QUuid::createUuid();
        QVERIFY(o.live.setBackground(BackgroundRef::media(next), {TransitionKind::Fade, 60'000}));
        QTRY_COMPARE(o.player.showing().mediaAsset(), next);
        QTRY_VERIFY((o.player.frontSlot() == 0 ? o.player.slotA() : o.player.slotB()).opacity > 0);
        o.wait(300);
        o.drawVideo();
        QCOMPARE(o.numbers().at(1), QStringLiteral("Longest gap: 340 ms"));
    }

    // A paused video keeps showing the same frame, so nothing moves. When the video resumes, the pause
    // doesn't count as a gap.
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

    // A cleared video keeps playing, but no output shows it.
    void aClearedVideoHasNoNumbers()
    {
        Output o;
        o.playVideo();
        o.drawVideo();
        o.numbers();
        o.live.clearBackground();
        QTRY_VERIFY(!o.player.movingVideoIn(&o.picture));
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
        o.background.setParentItem(&elsewhere);
        QVERIFY(o.live.setBackground(BackgroundRef::media(QUuid::createUuid()), {TransitionKind::Fade, 60'000}));
        QTRY_VERIFY(o.player.animatesIn(&elsewhere));
        QTRY_VERIFY(o.player.movingVideoIn(&elsewhere));
        o.wait(1000);
        o.deliverVideoFrame();
        QCOMPARE(o.numbers(), QStringList{"Idle: nothing is changing"});
    }

    // The time that an output takes to move to another display isn't a gap.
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

    // macOS stops drawing a window that's covered or on a sleeping display.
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

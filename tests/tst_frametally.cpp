#include "output/frametally.h"

#include <QtTest>

using namespace visualis;

namespace {

constexpr qint64 kMs = 1'000'000;
constexpr qint64 kSecond = 1000 * kMs;

// Draws frames on an output and moves the time by hand.
struct Output
{
    qint64 now = 5 * kSecond;
    FrameTally tally{now};

    void wait(double ms) { now += qint64(ms * kMs); }
    void draw()
    {
        tally.syncStarting();
        tally.synced();
        tally.frameShown(now);
    }
    // Draws `count` frames, each one `ms` after the frame before it.
    void draw(int count, double ms)
    {
        for (int i = 0; i < count; ++i) {
            wait(ms);
            draw();
        }
    }
    FrameTally::Reading take() { return tally.take(now); }
};

} // namespace

class FrameTallyTest : public QObject
{
    Q_OBJECT

private slots:
    void aStillSlideDrawsNothingAndHasNoGap()
    {
        Output o;
        o.wait(1000);
        const auto r = o.take();
        QCOMPARE(r.frames, 0);
        QCOMPARE(r.longestGapMs, 0.0);
    }

    void steadyFramesAreCountedWithTheTimeBetweenThem()
    {
        Output o;
        o.draw(50, 20);
        const auto r = o.take();
        QCOMPARE(r.frames, 50);
        QCOMPARE(r.longestGapMs, 20.0);
    }

    // The reading is a rate, so a GUI thread that was busy doesn't make the output look faster.
    void aLateReadingIsStillPerSecond()
    {
        Output o;
        o.draw(100, 20);
        QCOMPARE(o.take().frames, 50);
    }

    void eachReadingStartsAgain()
    {
        Output o;
        o.draw(20, 20);
        o.wait(90);
        o.draw(10, 20);
        o.wait(310);
        QCOMPARE(o.take().longestGapMs, 110.0);
        o.draw(50, 20);
        const auto r = o.take();
        QCOMPARE(r.frames, 50);
        QCOMPARE(r.longestGapMs, 20.0);
        o.wait(1000);
        QCOMPARE(o.take().frames, 0);
    }

    // A fade that hitches: frames before and after show that something was moving.
    void aHitchInAFadeIsTheLongestGap()
    {
        Output o;
        o.draw(10, 16);
        o.wait(184);
        o.draw(10, 16);
        QCOMPARE(o.take().longestGapMs, 200.0);
    }

    // The stage clock ticks and slides are cut on their own time. Nothing moves between them.
    void singleFramesCloseTogetherAreNotAGap()
    {
        Output o;
        o.draw(2, 16);   // a cut that takes two frames
        o.wait(150);
        o.draw(2, 16);   // the clock
        o.wait(200);
        o.draw(2, 16);
        o.wait(554);
        const auto r = o.take();
        QCOMPARE(r.frames, 6);
        QCOMPARE(r.longestGapMs, 0.0);
    }

    // The time after a fade isn't a gap, whether one more frame or another fade follows it.
    void theTimeAfterAFadeIsNotAGap()
    {
        Output o;
        o.draw(20, 16);
        o.wait(180);
        o.draw();
        o.wait(500);
        o.draw(20, 16);
        QCOMPARE(o.take().longestGapMs, 16.0);
    }

    // A playing video always moves, so a wait for its next frame is a gap, however long.
    void aStalledVideoIsAGapWhileItLasts()
    {
        Output o;
        o.tally.setVideoMoving(true);
        o.draw(10, 40);
        o.wait(600);
        QCOMPARE(o.take().longestGapMs, 600.0);
        o.wait(1000);
        const auto stalled = o.take();
        QCOMPARE(stalled.frames, 0);
        QCOMPARE(stalled.longestGapMs, 1600.0);
        o.draw(1, 100);
        QCOMPARE(o.take().longestGapMs, 1700.0);
    }

    void theStatisticsOwnRedrawIsNotCounted()
    {
        Output o;
        o.draw(1, 10);
        o.take();
        o.tally.expectOwnRedraw();
        o.wait(16);
        o.draw();
        o.wait(984);
        QCOMPARE(o.take().frames, 0);
        o.draw(1, 10);   // the next one is a slide
        QCOMPARE(o.take().frames > 0, true);
    }

    // At 60 frames a second there is no extra frame: the statistics are drawn in one that was due.
    void aRedrawInAFrameThatWasDueAnywayIsCounted()
    {
        Output o;
        o.tally.setRefreshRate(50);
        o.draw(25, 20);
        o.tally.expectOwnRedraw();
        o.draw(25, 20);
        const auto r = o.take();
        QCOMPARE(r.frames, 50);
        QCOMPARE(r.longestGapMs, 20.0);
    }

    // At 25 frames a second on a 50 Hz display, the redraw falls between two frames of the video.
    void aRedrawBetweenTwoVideoFramesIsNotCounted()
    {
        Output o;
        o.tally.setRefreshRate(50);
        o.tally.setVideoMoving(true);
        for (int i = 0; i < 25; ++i) {
            o.wait(20);
            if (i == 12) {
                o.tally.expectOwnRedraw();
                o.draw();
            }
            o.wait(20);
            o.tally.videoFrameArrived(40'000);
            if (i == 20)
                o.tally.expectOwnRedraw();   // drawn with the video's frame, so that frame counts
            o.draw();
        }
        const auto r = o.take();
        QCOMPARE(r.frames, 25);
        QCOMPARE(r.longestGapMs, 40.0);
        QCOMPARE(r.videoArrived, 25);
        QCOMPARE(r.videoDrawn, 25);
        QCOMPARE(r.videoRate, 25.0);
    }

    // Two frames arrive before the output draws, so it draws only the newer one.
    void aVideoFrameReplacedBeforeItsDrawnIsDropped()
    {
        Output o;
        o.tally.setVideoMoving(true);
        for (int i = 0; i < 25; ++i) {
            o.wait(40);
            o.tally.videoFrameArrived(20'000);
            o.tally.videoFrameArrived(20'000);
            o.draw();
        }
        const auto r = o.take();
        QCOMPARE(r.videoRate, 50.0);
        QCOMPARE(r.videoArrived, 50);
        QCOMPARE(r.videoDrawn, 25);
    }

    // A frame that arrives during a sync may be drawn now or in the next frame. It isn't dropped.
    void aVideoFrameThatArrivesDuringASyncIsNotDropped()
    {
        Output o;
        for (int i = 0; i < 25; ++i) {
            o.wait(40);
            o.tally.syncStarting();
            o.tally.videoFrameArrived(40'000);
            o.tally.synced();
            o.tally.frameShown(o.now);
        }
        QCOMPARE(o.take().videoDrawn, 25);
    }

    void aVideoWithoutFrameTimesHasNoRate()
    {
        Output o;
        o.tally.videoFrameArrived(0);
        o.wait(1000);
        o.draw();
        QCOMPARE(o.take().videoRate, 0.0);
    }
};

QTEST_GUILESS_MAIN(FrameTallyTest)
#include "tst_frametally.moc"

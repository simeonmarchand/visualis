#include "output/frametally.h"

#include <QtTest>

using namespace visualis;

namespace {

constexpr qint64 kMs = 1'000'000;

// Draws frames on an output and sets the time by hand.
struct Output
{
    qint64 now = 5000 * kMs;
    FrameTally frames{now};
    VideoTally video{now};

    void wait(int ms) { now += ms * kMs; }
    void animate(bool on) { frames.setAnimating(on, now); }
    void draw()
    {
        video.syncStarting();
        frames.synced();
        if (video.synced())
            frames.drawsNewVideo();
        frames.frameShown(now);
        video.frameShown(now);
    }
    // Draws `count` frames, each one `ms` after the frame before it.
    void draw(int count, int ms)
    {
        for (int i = 0; i < count; ++i) {
            wait(ms);
            draw();
        }
    }
    FrameTally::Reading take() { return frames.take(now); }
    double videoGapMs() { return double(video.takeLongestGap(now)) / kMs; }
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

    void anAnimationsFramesAreCountedWithTheTimeBetweenThem()
    {
        Output o;
        o.animate(true);
        o.draw(50, 20);
        const auto r = o.take();
        QCOMPARE(r.frames, 50);
        QCOMPARE(r.longestGapMs, 20.0);
    }

    // The reading is a rate, so a busy GUI thread doesn't make the output look faster.
    void aLateReadingIsStillPerSecond()
    {
        Output o;
        o.draw(100, 20);
        QCOMPARE(o.take().frames, 50);
    }

    void eachReadingStartsAgain()
    {
        Output o;
        o.animate(true);
        o.draw(25, 20);
        o.draw(1, 100);
        o.draw(20, 20);
        QCOMPARE(o.take().longestGapMs, 100.0);
        o.draw(50, 20);
        QCOMPARE(o.take().longestGapMs, 20.0);
        o.animate(false);
        o.wait(1000);
        const auto r = o.take();
        QCOMPARE(r.frames, 0);
        QCOMPARE(r.longestGapMs, 0.0);
    }

    // The GUI thread is blocked in the middle of a fade.
    void aLongStallInAFadeIsAGap()
    {
        Output o;
        o.animate(true);
        o.draw(10, 16);
        o.wait(384);
        o.draw(10, 16);
        QCOMPARE(o.take().longestGapMs, 400.0);
    }

    // The GUI thread is blocked for longer than the fade, so the fade ends before the late frame is
    // drawn.
    void aStallAtTheEndOfAFadeIsAGap()
    {
        Output o;
        o.animate(true);
        o.draw(10, 16);
        o.wait(400);
        o.animate(false);
        o.draw();
        QCOMPARE(o.take().longestGapMs, 400.0);
    }

    void aStallThatIsStillGoingOnIsAGap()
    {
        Output o;
        o.animate(true);
        o.draw(10, 16);
        o.wait(700);
        QCOMPARE(o.take().longestGapMs, 700.0);
    }

    // A slide cut, the stage clock and the wait before a fade are not gaps, however close together they
    // are.
    void stillnessIsNotAGap()
    {
        Output o;
        o.draw(4, 16);
        o.wait(150);
        o.draw(4, 16);
        o.wait(3000);
        o.animate(true);
        o.draw(10, 16);
        o.animate(false);
        o.wait(180);
        o.draw(4, 16);
        QCOMPARE(o.take().longestGapMs, 16.0);
    }

    void theStatisticsOwnRedrawIsNotCounted()
    {
        Output o;
        o.draw(1, 10);
        o.take();
        o.frames.expectOwnRedraw();
        o.draw(1, 16);
        o.wait(984);
        QCOMPARE(o.take().frames, 0);
        o.draw(1, 1000);   // the next one is a slide
        QCOMPARE(o.take().frames, 1);
    }

    // An animation needs no extra frame, because the statistics are drawn in a frame that was due.
    void aRedrawInAFrameThatWasDueAnywayIsCounted()
    {
        Output o;
        o.animate(true);
        o.draw(25, 20);
        o.frames.expectOwnRedraw();
        o.draw(25, 20);
        const auto r = o.take();
        QCOMPARE(r.frames, 50);
        QCOMPARE(r.longestGapMs, 20.0);
    }

    // The redraw happens between two frames of the video, or in the same frame as one of them.
    void aRedrawIsCountedOnlyWithANewVideoFrame()
    {
        Output o;
        for (int i = 0; i < 25; ++i) {
            o.wait(20);
            if (i == 12) {
                o.frames.expectOwnRedraw();
                o.draw();
            }
            o.wait(20);
            o.video.frameArrived(40'000);
            if (i == 20)
                o.frames.expectOwnRedraw();
            o.draw();
        }
        QCOMPARE(o.take().frames, 25);
        QCOMPARE(o.videoGapMs(), 40.0);
        const auto r = o.video.take(o.now);
        QVERIFY(r);
        QCOMPARE(r->arrived, 25);
        QCOMPARE(r->drawn, 25);
        QCOMPARE(r->rate, 25.0);
    }

    // Two frames arrive before the output draws, so it draws only the newer one.
    void aVideoFrameReplacedBeforeItsDrawnIsDropped()
    {
        Output o;
        for (int i = 0; i < 25; ++i) {
            o.wait(40);
            o.video.frameArrived(20'000);
            o.video.frameArrived(20'000);
            o.draw();
        }
        const auto r = o.video.take(o.now);
        QVERIFY(r);
        QCOMPARE(r->rate, 50.0);
        QCOMPARE(r->arrived, 50);
        QCOMPARE(r->drawn, 25);
        QCOMPARE(r->dropped, 25);
    }

    // A frame that arrives during a sync may be drawn now or in the next frame. It isn't dropped.
    void aVideoFrameThatArrivesDuringASyncIsNotDropped()
    {
        Output o;
        for (int i = 0; i < 25; ++i) {
            o.wait(40);
            o.video.syncStarting();
            o.video.frameArrived(40'000);
            o.video.synced();
            o.video.frameShown(o.now);
        }
        const auto r = o.video.take(o.now);
        QVERIFY(r);
        QCOMPARE(r->arrived, 25);
        QCOMPARE(r->drawn, 24);   // the last one waits for the next frame
        QCOMPARE(r->dropped, 0);
    }

    // A sync takes half a second while a 60 fps video plays on. The output drew at most one of those
    // frames then, and it draws the newest one now.
    void videoFramesThatPileUpDuringASyncAreDropped()
    {
        Output o;
        o.video.syncStarting();
        for (int i = 0; i < 30; ++i)
            o.video.frameArrived(16'667);
        o.wait(500);
        o.video.synced();
        o.video.frameShown(o.now);
        o.draw(1, 500);
        const auto r = o.video.take(o.now);
        QVERIFY(r);
        QCOMPARE(r->arrived, 30);
        QCOMPARE(r->drawn, 1);
        QCOMPARE(r->dropped, 28);
    }

    // The video is as steady as before, so the panel mustn't show a hitch. The frame that arrived during
    // the sync asks for the next one, which comes on time. It counts once, although the panel's redraw
    // shares the sync.
    void aVideoFrameThatArrivesDuringASyncIsNotAGap()
    {
        Output o;
        for (int i = 0; i < 25; ++i) {
            o.wait(i == 13 ? 30 : 40);
            if (i == 12) {
                o.frames.expectOwnRedraw();
                o.video.syncStarting();
                o.video.frameArrived(40'000);
                o.frames.synced();
                if (o.video.synced())
                    o.frames.drawsNewVideo();
                o.frames.frameShown(o.now);
                o.video.frameShown(o.now);
                o.wait(10);
                o.draw();
            } else {
                o.video.frameArrived(40'000);
                o.draw();
            }
        }
        QCOMPARE(o.videoGapMs(), 50.0);   // drawn 10 ms late, not a whole frame late
        QCOMPARE(o.take().frames, 25);
        const auto r = o.video.take(o.now);
        QVERIFY(r);
        QCOMPARE(r->arrived, 25);
        QCOMPARE(r->drawn, 25);
        QCOMPARE(r->dropped, 0);
    }

    // The output draws nothing for a second while the decoder plays on. The frames count as dropped once
    // a newer one is drawn instead.
    void framesThatArriveInAStallAreNotDrawn()
    {
        Output o;
        for (int i = 0; i < 25; ++i) {
            o.wait(40);
            o.video.frameArrived(40'000);
        }
        const auto stalled = o.video.take(o.now);
        QVERIFY(stalled);
        QCOMPARE(stalled->arrived, 25);
        QCOMPARE(stalled->drawn, 0);
        QCOMPARE(stalled->dropped, 0);
        o.draw(1, 1000);
        const auto after = o.video.take(o.now);
        QVERIFY(after);
        QCOMPARE(after->arrived, 0);
        QCOMPARE(after->drawn, 1);
        QCOMPARE(after->dropped, 24);
    }

    // The clock and a text fade also draw frames, but they don't move the video.
    void otherFramesDontHideAStalledVideo()
    {
        Output o;
        o.video.frameArrived(40'000);
        o.draw(1, 40);
        o.animate(true);
        o.draw(30, 20);
        QCOMPARE(o.take().longestGapMs, 20.0);
        QCOMPARE(o.videoGapMs(), 600.0);
        o.wait(1000);
        QCOMPARE(o.videoGapMs(), 1600.0);   // it's still waiting
    }

    // Over a fraction of a second, one frame would read as hundreds per second.
    void aVideoIsReadOnlyAfterHalfASecond()
    {
        Output o;
        o.video.frameArrived(40'000);
        o.draw(1, 5);
        QVERIFY(!o.video.take(o.now));
        for (int i = 0; i < 24; ++i) {
            o.wait(40);
            o.video.frameArrived(40'000);
            o.draw();
        }
        o.wait(35);
        const auto r = o.video.take(o.now);
        QVERIFY(r);
        QCOMPARE(r->arrived, 25);   // the first one is in it
    }

    void aVideoWithoutFrameTimesHasNoRate()
    {
        Output o;
        o.video.frameArrived(0);
        o.draw(1, 1000);
        const auto r = o.video.take(o.now);
        QVERIFY(r);
        QCOMPARE(r->rate, 0.0);
    }
};

QTEST_GUILESS_MAIN(FrameTallyTest)
#include "tst_frametally.moc"

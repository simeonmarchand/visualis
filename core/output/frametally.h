#pragma once

#include <QtTypes>

#include <atomic>
#include <optional>

namespace visualis {

// These count frames for the performance statistics (#425). Every time is in monotonic nanoseconds,
// and the caller passes it in. The render thread and the video decoder's thread report frames, and the
// GUI thread takes a reading. They share only atomics, so counting never holds up a frame.

// The longest wait for a frame since it was last taken. Any thread.
class LongestGap
{
public:
    void add(qint64 ns);
    qint64 take() { return m_ns.exchange(0); }

private:
    std::atomic<qint64> m_ns{0};
};

// Counts the frames one output draws. It lasts as long as the output stays in its window and on its
// display.
class FrameTally
{
public:
    struct Reading
    {
        int frames = 0;   // per second, so a late reading doesn't raise it
        // The longest wait for a frame while something moved, or 0 when nothing did.
        double longestGapMs = 0;
    };

    explicit FrameTally(qint64 nowNs) : m_takenNs(nowNs) {}

    // GUI thread.
    // Whether a fade or a push runs on the output. It draws every frame then, so any wait is a gap.
    void setAnimating(bool animating, qint64 nowNs);
    // The statistics are about to change what they show. The frame that draws only that isn't counted.
    void expectOwnRedraw() { m_ownRedrawDue = true; }
    // Adds the gap of a video that's no longer measured.
    void addGap(qint64 ns) { m_longest.add(ns); }
    Reading take(qint64 nowNs);

    // Render thread, in this order for each frame.
    void synced();
    void drawsNewVideo() { m_newVideo = true; }   // only if VideoTally::synced() says so
    void frameShown(qint64 nowNs);

private:
    // How long the animation has waited for a frame, or 0 when nothing animates.
    qint64 animationWait(qint64 nowNs) const;

    std::atomic<qint64> m_animatingSinceNs{0};   // 0 when nothing animates
    std::atomic<bool> m_ownRedrawDue{false};
    std::atomic<int> m_frames{0};
    std::atomic<qint64> m_lastFrameNs{0};
    LongestGap m_longest;

    // Render thread only.
    bool m_ownRedraw = false;
    bool m_newVideo = false;

    qint64 m_takenNs;   // GUI thread only
};

// Counts the frames of one playing video on one output. Make a new one for another video, and when a
// paused or hidden video plays on.
class VideoTally
{
public:
    // The counts are per second, as in FrameTally.
    struct Reading
    {
        int arrived = 0;
        int drawn = 0;     // the others were replaced by a newer frame before the output drew them
        double rate = 0;   // the video's own frame rate, or 0 if its frames don't say
    };

    explicit VideoTally(qint64 nowNs) : m_lastDrawnNs(nowNs), m_takenNs(nowNs) {}

    // GUI thread.
    // The longest wait for a new frame of the video, including the wait that's going on.
    qint64 takeLongestGap(qint64 nowNs);
    // Nothing in the first half second, which is too short to count frames per second. The next
    // reading includes that time.
    std::optional<Reading> take(qint64 nowNs);

    // Render thread, in this order for each frame.
    void syncStarting() { m_arrivedAtSync = m_arrived.load(); }
    bool synced();   // whether this frame draws a new frame of the video
    void frameShown(qint64 nowNs);

    // Decoder thread. `durationUs` is how long the frame shows, or 0 if it doesn't say.
    void frameArrived(qint64 durationUs);

private:
    std::atomic<qint64> m_arrived{0};   // since the start
    std::atomic<qint64> m_dropped{0};   // since the last reading
    std::atomic<qint64> m_durationUs{0};
    std::atomic<qint64> m_lastDrawnNs;
    LongestGap m_longest;

    // Render thread only.
    qint64 m_arrivedAtSync = 0;   // m_arrived when the sync started
    qint64 m_seen = 0;            // m_arrived when the last sync ended
    bool m_drawsNew = false;

    // GUI thread only.
    qint64 m_takenNs;
    qint64 m_arrivedTaken = 0;
};

} // namespace visualis

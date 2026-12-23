#pragma once

#include <QtTypes>

#include <atomic>
#include <optional>

namespace visualis {

// These classes count frames for the performance statistics (#425). Every time is in monotonic
// nanoseconds, and the caller passes it in. The render thread and the video decoder's thread report
// frames, and the GUI thread takes a reading. They share only atomics, so counting never blocks a
// frame.

// The longest wait for a frame since the last time it was taken. Any thread can use it.
class LongestGap
{
public:
    void add(qint64 ns);
    qint64 take() { return m_ns.exchange(0); }

private:
    std::atomic<qint64> m_ns{0};
};

// Counts the frames that one output draws. Make a new one when the output moves to another window or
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

    // Call these on the GUI thread.
    // Sets whether a fade or a push runs on the output. The output then draws every frame, so any wait
    // is a gap.
    void setAnimating(bool animating, qint64 nowNs);
    // Call this before the statistics change their text. A frame that draws only that change isn't
    // counted.
    void expectOwnRedraw() { m_ownRedrawDue = true; }
    // Adds the gap of a video that's no longer measured.
    void addGap(qint64 ns) { m_longest.add(ns); }
    Reading take(qint64 nowNs);

    // Call these on the render thread, in this order for each frame.
    void synced();
    void drawsNewVideo() { m_newVideo = true; }   // only if VideoTally::synced() says so
    void frameShown(qint64 nowNs);

private:
    // Returns how long the animation has waited for a frame, or 0 when nothing animates.
    qint64 animationWait(qint64 nowNs) const;

    std::atomic<qint64> m_animatingSinceNs{0};   // 0 when nothing animates
    std::atomic<bool> m_ownRedrawDue{false};
    std::atomic<int> m_frames{0};
    std::atomic<qint64> m_lastFrameNs{0};
    LongestGap m_longest;

    // Only the render thread uses these.
    bool m_ownRedraw = false;
    bool m_newVideo = false;

    qint64 m_takenNs;   // GUI thread only
};

// Counts the frames of one playing video on one output. Make a new one for another video, and when a
// paused or hidden video resumes.
class VideoTally
{
public:
    // The counts are per second, as in FrameTally. A frame can arrive in one reading and be drawn or
    // dropped in the next, so they don't always add up.
    struct Reading
    {
        int arrived = 0;
        int drawn = 0;
        int dropped = 0;   // replaced by a newer frame before the output drew them
        double rate = 0;   // the video's own frame rate, or 0 if its frames don't say
    };

    explicit VideoTally(qint64 nowNs) : m_lastDrawnNs(nowNs), m_takenNs(nowNs) {}

    // Call these on the GUI thread.
    // The longest wait for a new frame of the video, including the current wait.
    qint64 takeLongestGap(qint64 nowNs);
    // Returns nothing in the first half second, which is too short to count frames per second. The next
    // reading includes that time.
    std::optional<Reading> take(qint64 nowNs);

    // Call these on the render thread, in this order for each frame.
    void syncStarting() { m_arrivedAtSync = m_arrived.load(); }
    bool synced();   // whether this frame draws a new frame of the video
    void frameShown(qint64 nowNs);

    // Call this on the decoder thread. `durationUs` is how long the frame shows, or 0 if the frame
    // doesn't specify it.
    void frameArrived(qint64 durationUs);

private:
    std::atomic<qint64> m_arrived{0};   // since the start
    std::atomic<qint64> m_drawn{0}, m_dropped{0};   // since the last reading
    std::atomic<qint64> m_durationUs{0};
    std::atomic<qint64> m_lastDrawnNs;
    LongestGap m_longest;

    // Only the render thread uses these.
    qint64 m_arrivedAtSync = 0;   // m_arrived when the sync started
    qint64 m_arrivedAtLastSync = 0;   // the same for the sync before
    qint64 m_seen = 0;            // m_arrived when the last sync ended
    bool m_drawsNew = false;

    // Only the GUI thread uses these.
    qint64 m_takenNs;
    qint64 m_arrivedTaken = 0;
};

} // namespace visualis

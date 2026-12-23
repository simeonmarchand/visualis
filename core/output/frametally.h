#pragma once

#include <QtTypes>

#include <atomic>

namespace visualis {

// Counts the frames one output draws, for the performance statistics (#425). Every time is in
// monotonic nanoseconds, and the caller passes it in.
//
// The render thread and the video decoder's thread report frames, and the GUI thread takes a reading.
// They share only atomics, so counting never holds up a frame. To start over, for example with
// another video, make a new tally.
class FrameTally
{
public:
    // What happened since the last reading. The counts are per second, so a late reading doesn't
    // raise them.
    struct Reading
    {
        int frames = 0;
        // The longest time between two frames while something moved. 0 when nothing did.
        double longestGapMs = 0;
        // The frames of the video that arrived at this output, and the ones it drew. The others were
        // replaced by a newer frame before the output drew them.
        int videoArrived = 0;
        int videoDrawn = 0;
        // The video's own frame rate, or 0 if its frames don't say.
        double videoRate = 0;
    };

    explicit FrameTally(qint64 nowNs) : m_takenNs(nowNs) {}

    // GUI thread.
    void setRefreshRate(double hz);
    // Whether a video is playing where this output shows it. If it is, any wait for a frame is a gap.
    void setVideoMoving(bool moving) { m_videoMoving = moving; }
    // The statistics are about to change what they show. The frame that draws only that isn't counted.
    void expectOwnRedraw() { m_ownRedrawDue = true; }
    Reading take(qint64 nowNs);

    // Render thread, in this order for each frame.
    void syncStarting() { m_videoAtSync = m_videoArrived.load(); }
    void synced();
    void frameShown(qint64 nowNs);

    // Decoder thread. `durationUs` is how long the frame shows, or 0 if it doesn't say.
    void videoFrameArrived(qint64 durationUs);

private:
    void addInterval(qint64 ns);
    void raiseLongest(qint64 ns);

    std::atomic<qint64> m_refreshNs{1'000'000'000 / 60};
    std::atomic<bool> m_videoMoving{false};
    std::atomic<bool> m_ownRedrawDue{false};
    std::atomic<int> m_frames{0};
    std::atomic<qint64> m_lastFrameNs{0};
    std::atomic<qint64> m_longestNs{0};
    std::atomic<qint64> m_videoArrived{0};   // since the start
    std::atomic<qint64> m_videoDurationUs{0};
    std::atomic<int> m_videoDropped{0};

    // Render thread only.
    qint64 m_videoAtSync = 0;   // m_videoArrived when the sync started
    qint64 m_videoSeen = 0;     // m_videoArrived when the last sync ended
    bool m_syncedOwnRedraw = false;
    bool m_syncedVideo = false;
    qint64 m_previousNs = 0;   // the interval before the last frame
    int m_run = 0;             // how many short intervals in a row
    qint64 m_heldNs = 0;       // a gap that counts once the frames after it show that something moved

    // GUI thread only.
    qint64 m_takenNs;
    qint64 m_videoTaken = 0;
};

} // namespace visualis

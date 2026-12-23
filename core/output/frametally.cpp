#include "output/frametally.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace visualis {

namespace {

constexpr qint64 kMs = 1'000'000;
constexpr qint64 kSecond = 1000 * kMs;
// Frames this close together may be part of a movement.
constexpr qint64 kShort = 100 * kMs;
// How many short intervals in a row show that something moves. A cut or a clock tick can take two
// or three frames.
constexpr int kMoving = 3;
// Without a video, a longer wait between two movements counts as standing still.
constexpr qint64 kLongestHitch = 250 * kMs;

} // namespace

void FrameTally::setRefreshRate(double hz)
{
    if (hz > 0)
        m_refreshNs = qint64(kSecond / hz);
}

void FrameTally::synced()
{
    // A frame that arrives during the sync may be drawn now or next time, so only the frames that
    // were there before it are sure to have been replaced.
    const qint64 fresh = m_videoAtSync - m_videoSeen;
    if (fresh > 0) {
        m_syncedVideo = true;
        m_videoDropped += int(fresh - 1);
    }
    m_videoSeen = m_videoArrived.load();
    if (m_ownRedrawDue.exchange(false))
        m_syncedOwnRedraw = true;
}

void FrameTally::frameShown(qint64 nowNs)
{
    const bool ownRedraw = std::exchange(m_syncedOwnRedraw, false);
    const bool newVideo = std::exchange(m_syncedVideo, false);
    const qint64 last = m_lastFrameNs.load();
    const qint64 interval = last ? nowNs - last : 0;
    // The statistics are drawn in a frame that was due anyway if the video has a new frame, or if
    // the output draws at every refresh.
    const auto atRefresh = [refresh = m_refreshNs.load()](qint64 ns) { return ns > 0 && ns <= refresh * 3 / 2; };
    if (ownRedraw && !newVideo && !(atRefresh(interval) && atRefresh(m_previousNs)))
        return;
    ++m_frames;
    m_lastFrameNs = nowNs;
    if (interval > 0)
        addInterval(interval);
}

void FrameTally::addInterval(qint64 ns)
{
    m_previousNs = ns;
    const bool isShort = ns <= kShort;
    if (m_videoMoving) {
        raiseLongest(ns);
        m_heldNs = 0;
    } else if (isShort) {
        m_heldNs = std::max(m_heldNs, ns);
        if (m_run + 1 >= kMoving)
            raiseLongest(std::exchange(m_heldNs, 0));
    } else {
        m_heldNs = m_run >= kMoving && ns <= kLongestHitch ? ns : 0;
    }
    m_run = isShort ? std::min(m_run + 1, kMoving) : 0;
}

void FrameTally::raiseLongest(qint64 ns)
{
    // take() may reset it meanwhile.
    qint64 longest = m_longestNs.load();
    while (longest < ns && !m_longestNs.compare_exchange_weak(longest, ns)) {
    }
}

void FrameTally::videoFrameArrived(qint64 durationUs)
{
    m_videoDurationUs = durationUs;
    ++m_videoArrived;
}

FrameTally::Reading FrameTally::take(qint64 nowNs)
{
    const double seconds = double(nowNs - m_takenNs) / kSecond;
    m_takenNs = nowNs;
    const auto perSecond = [seconds](qint64 count) { return seconds > 0 ? int(std::lround(count / seconds)) : 0; };

    Reading r;
    r.frames = perSecond(m_frames.exchange(0));
    qint64 longest = m_longestNs.exchange(0);
    // The video may still be waiting for its next frame.
    if (const qint64 last = m_lastFrameNs.load(); last && m_videoMoving)
        longest = std::max(longest, nowNs - last);
    r.longestGapMs = double(longest) / kMs;

    const qint64 arrived = m_videoArrived.load();
    const qint64 fresh = arrived - std::exchange(m_videoTaken, arrived);
    r.videoArrived = perSecond(fresh);
    r.videoDrawn = perSecond(std::max<qint64>(fresh - m_videoDropped.exchange(0), 0));
    if (const qint64 duration = m_videoDurationUs.load(); duration > 0)
        r.videoRate = 1e6 / double(duration);
    return r;
}

} // namespace visualis

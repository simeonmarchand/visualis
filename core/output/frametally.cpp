#include "output/frametally.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace visualis {

namespace {

constexpr qint64 kMs = 1'000'000;
constexpr qint64 kSecond = 1000 * kMs;

int perSecond(qint64 count, qint64 ns)
{
    return ns > 0 ? int(std::lround(double(count) * kSecond / double(ns))) : 0;
}

} // namespace

void LongestGap::add(qint64 ns)
{
    // take() may reset it in the meantime.
    qint64 longest = m_ns.load();
    while (longest < ns && !m_ns.compare_exchange_weak(longest, ns)) {
    }
}

qint64 FrameTally::animationWait(qint64 nowNs) const
{
    const qint64 since = m_animatingSinceNs.load();
    return since ? nowNs - std::max(since, m_lastFrameNs.load()) : 0;
}

void FrameTally::setAnimating(bool animating, qint64 nowNs)
{
    if (animating == (m_animatingSinceNs != 0))
        return;
    // A blocked GUI thread can end the animation before it draws the late frame.
    m_longest.add(animationWait(nowNs));
    m_animatingSinceNs = animating ? nowNs : 0;
}

void FrameTally::synced()
{
    if (m_ownRedrawDue.exchange(false))
        m_ownRedraw = true;
}

void FrameTally::frameShown(qint64 nowNs)
{
    const bool newVideo = std::exchange(m_newVideo, false);
    // During an animation, or with a new frame of a video, this frame was due anyway.
    if (std::exchange(m_ownRedraw, false) && !newVideo && !m_animatingSinceNs)
        return;
    ++m_frames;
    m_longest.add(animationWait(nowNs));
    m_lastFrameNs = nowNs;
}

FrameTally::Reading FrameTally::take(qint64 nowNs)
{
    m_longest.add(animationWait(nowNs));
    return {perSecond(m_frames.exchange(0), nowNs - std::exchange(m_takenNs, nowNs)), double(m_longest.take()) / kMs};
}

bool VideoTally::synced()
{
    // A frame that arrives during a sync may be drawn now or in the next frame, which it asks for. It
    // counts as new then.
    const qint64 last = std::exchange(m_arrivedAtLastSync, m_arrivedAtSync);
    m_drawsNew = m_arrivedAtSync > last;
    // Of the frames since the last sync started, this one draws the newest, and the last sync may have
    // drawn one that arrived during it. The others were replaced.
    const qint64 maybeDrawn = m_seen > last ? 1 : 0;
    m_dropped += std::max<qint64>(m_arrivedAtSync - last - 1 - maybeDrawn, 0);
    m_seen = m_arrived.load();
    return m_drawsNew;
}

void VideoTally::frameShown(qint64 nowNs)
{
    if (!std::exchange(m_drawsNew, false))
        return;
    ++m_drawn;
    m_longest.add(nowNs - m_lastDrawnNs.exchange(nowNs));
}

void VideoTally::frameArrived(qint64 durationUs)
{
    m_durationUs = durationUs;
    ++m_arrived;
}

qint64 VideoTally::takeLongestGap(qint64 nowNs)
{
    m_longest.add(nowNs - m_lastDrawnNs.load());
    return m_longest.take();
}

std::optional<VideoTally::Reading> VideoTally::take(qint64 nowNs)
{
    const qint64 elapsed = nowNs - m_takenNs;
    if (elapsed < kSecond / 2)
        return std::nullopt;
    m_takenNs = nowNs;
    const qint64 total = m_arrived.load();
    const qint64 arrived = total - std::exchange(m_arrivedTaken, total);
    const qint64 duration = m_durationUs.load();
    return Reading{perSecond(arrived, elapsed), perSecond(m_drawn.exchange(0), elapsed),
                   perSecond(m_dropped.exchange(0), elapsed), duration > 0 ? 1e6 / double(duration) : 0};
}

} // namespace visualis

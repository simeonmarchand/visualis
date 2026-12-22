#include "live/stagetimerstate.h"

#include <algorithm>

namespace visualis {

void StageTimerState::applyEdit(const StageTimer &timer, bool newTiming)
{
    if (m_live.isNull() || timer.id != m_live.timer.id)
        return;
    if (newTiming) {
        put(startStageTimer(timer, m_now()));
        return;
    }
    LiveStageTimer renamed = m_live;
    renamed.timer.name = timer.name;
    put(renamed);
}

bool StageTimerState::start(const QUuid &id)
{
    const auto found = std::find_if(m_saved.cbegin(), m_saved.cend(), [&id](const StageTimer &t) { return t.id == id; });
    return found != m_saved.cend() && id != m_live.timer.id && put(startStageTimer(*found, m_now()));
}

bool StageTimerState::pause()
{
    return !isPaused() && put(m_live.paused(m_now()));
}

bool StageTimerState::resume()
{
    return put(m_live.resumed(m_now()));
}

bool StageTimerState::restart()
{
    if (m_live.isNull())
        return false;
    put(startStageTimer(m_live.timer, m_now()));
    return true;
}

bool StageTimerState::clear()
{
    return put({});
}

bool StageTimerState::restore(const LiveStageTimer &timer)
{
    constexpr qint64 kDayMs = 24 * 60 * 60 * 1000;
    if (timer.isNull() || !timer.mark.isValid())
        return false;
    const qint64 reading = timer.reading(m_now());
    if (reading > kDayMs || reading < -kDayMs)
        return false;
    put(timer);
    return true;
}

bool StageTimerState::put(LiveStageTimer timer)
{
    timer.timer.extra = {};
    if (timer == m_live)
        return false;
    m_live = timer;
    emit changed();
    return true;
}

} // namespace visualis

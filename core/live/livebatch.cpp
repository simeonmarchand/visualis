#include "live/livestate.h"

#include <algorithm>
#include <utility>

// The part of LiveState that runs macros (#428). It holds the signals during a macro and records what the steps did.

namespace visualis {

LiveState::Batch::~Batch()
{
    if (--m_live.m_batches > 0)
        return;
    if (std::exchange(m_live.m_changeHeld, false))
        emit m_live.changed();
    if (std::exchange(m_live.m_slideHeld, false))
        emit m_live.slideWentLive();
}

void LiveState::noteHistory()
{
    const Layers now = clearedLayers();
    m_history.text += now.text && !m_noted.text;
    m_history.background += now.background && !m_noted.background;
    m_history.lowerThird += now.lowerThird && !m_noted.lowerThird;
    m_history.item += itemId() != m_notedItem;
    m_noted = now;
    m_notedItem = itemId();
}

void LiveState::sendChanged()
{
    noteHistory();
    if (m_batches > 0)
        m_changeHeld = true;
    else
        emit changed();
}

void LiveState::sendSlideWentLive()
{
    m_historyAtSlide = m_history;
    if (m_batches > 0)
        m_slideHeld = true;
    else
        emit slideWentLive();
}

std::optional<Macro> LiveState::macro(const QUuid &id) const
{
    const auto found = std::ranges::find(m_macros, id, &Macro::id);
    return found == m_macros.cend() ? std::nullopt : std::optional(*found);
}

} // namespace visualis

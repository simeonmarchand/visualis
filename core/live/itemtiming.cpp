#include "live/itemtiming.h"

#include "live/stagetimer.h"
#include "template/overrides.h"

#include <algorithm>

namespace visualis {

namespace {

constexpr qint64 kCarryOnMs = 60 * 1000;
constexpr qint64 kDayMs = 24 * 60 * 60 * 1000;

} // namespace

int importedSeconds(const ServiceItem &item)
{
    // Don't use the snapshot's arrangement.lengthSeconds. That is the length of the recording.
    return validPlannedSeconds(item.importSnapshot.value("lengthSeconds").toInt()).value_or(0);
}

int plannedSeconds(const ServiceItem &item)
{
    return overrides::ownPlannedSeconds(item.overrides).value_or(importedSeconds(item));
}

QString LiveItemTiming::text(const QDateTime &now) const
{
    if (isNull())
        return {};
    const QString elapsed = formatReading(startedAt.msecsTo(now), false);
    return plannedSeconds > 0 ? elapsed + QStringLiteral(" / ") + formatReading(plannedSeconds * 1000LL, false) : elapsed;
}

bool LiveItemTiming::canRestore(const QDateTime &now) const
{
    const qint64 ms = startedAt.msecsTo(now);
    return !isNull() && startedAt.isValid() && ms >= 0 && ms <= kDayMs;
}

void ItemClock::enter(const ServiceItem &item, const QDateTime &now)
{
    if (item.id != m_running.item) {
        m_left.removeIf([&now](const Left &left) { return left.at.msecsTo(now) >= kCarryOnMs; });
        const auto found = std::ranges::find(m_left, item.id, [](const Left &left) { return left.timing.item; });
        if (found != m_left.end()) {
            m_running = found->timing;
            // The items after it lose their times too. After an accidental Next into B and a
            // return to A, the real Next starts B from 0:00.
            m_left.erase(found, m_left.end());
        } else {
            if (!m_running.isNull())
                m_left << Left{m_running, now};
            m_running = {item.id, now.toUTC(), 0};
        }
    }
    updatePlanned(item);
}

void ItemClock::updatePlanned(const ServiceItem &item)
{
    if (!m_running.isNull() && item.id == m_running.item)
        m_running.plannedSeconds = plannedSeconds(item);
}

void ItemClock::restore(const LiveItemTiming &timing)
{
    m_running = timing;
    m_left.clear();
}

} // namespace visualis

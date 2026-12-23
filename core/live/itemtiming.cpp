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
    // Not the snapshot's arrangement.lengthSeconds, which is how long the recording is.
    return overrides::validPlannedSeconds(item.importSnapshot.value("lengthSeconds")).value_or(0);
}

int plannedSeconds(const ServiceItem &item)
{
    return overrides::plannedSeconds(item.overrides).value_or(importedSeconds(item));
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

void ItemClock::enter(const QUuid &service, const ServiceItem &item, const QDateTime &now)
{
    const auto isItem = [&](const LiveItemTiming &t) { return t.service == service && t.item == item.id; };
    if (!isItem(m_running)) {
        m_left.removeIf([&now](const Left &left) { return left.at.msecsTo(now) >= kCarryOnMs; });
        const auto found = std::ranges::find_if(m_left, isItem, &Left::timing);
        if (found != m_left.end()) {
            m_running = found->timing;
            // The items after it go too. After an accidental Next into B and back to A, the real
            // Next starts B from 0:00.
            m_left.erase(found, m_left.end());
        } else {
            if (!m_running.isNull())
                m_left << Left{m_running, now};
            m_running = {service, item.id, now.toUTC(), 0};
        }
    }
    setPlanned(visualis::plannedSeconds(item));
}

void ItemClock::setPlanned(int seconds)
{
    if (!m_running.isNull())
        m_running.plannedSeconds = seconds;
}

void ItemClock::restore(const LiveItemTiming &timing)
{
    m_running = timing;
    m_left.clear();
}

} // namespace visualis

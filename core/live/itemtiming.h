#pragma once

#include "service/service.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QUuid>

namespace visualis {

// Planning Center's length for the item in seconds (#562), as of the last import. 0 for none.
int importedSeconds(const ServiceItem &item);
// The item's planned length in seconds: the operator's own, else Planning Center's, else 0 for none.
int plannedSeconds(const ServiceItem &item);

// The service item whose time is running (#562). Like LiveStageTimer (live/stagetimer.h), it stores
// when it started and no reading, so nothing has to tick and it stays right while the Mac sleeps
// and after a crash.
struct LiveItemTiming {
    Q_GADGET

public:
    QUuid item;
    QDateTime startedAt;      // UTC
    int plannedSeconds = 0;   // 0 for none

    bool isNull() const { return item.isNull(); }
    // The time it has run, then its planned length: "3:10 / 5:00". Only "3:10" without a planned
    // length, and "" when it's null.
    Q_INVOKABLE QString text(const QDateTime &now) const;
    // Whether a timing from a crash journal can be correct: it started within the last day.
    bool canRestore(const QDateTime &now) const;

    bool operator==(const LiveItemTiming &) const = default;
};

// Decides whether an item that goes live starts its time, or carries on from before.
class ItemClock
{
public:
    // `item` went live at `now`. Going back to an item less than a minute after leaving it carries
    // its time on, with the time away counted. The items gone back over lose their time, so an
    // accidental Next doesn't count.
    void enter(const ServiceItem &item, const QDateTime &now);
    // Takes `item`'s planned length if its time is the one running.
    void updatePlanned(const ServiceItem &item);
    // Puts back a crash journal's timing.
    void restore(const LiveItemTiming &timing);

    const LiveItemTiming &running() const { return m_running; }

private:
    struct Left {
        LiveItemTiming timing;
        QDateTime at;
    };

    LiveItemTiming m_running;
    QList<Left> m_left;   // the items that led to the running one, oldest first
};

} // namespace visualis

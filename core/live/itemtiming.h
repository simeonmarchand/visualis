#pragma once

#include "service/service.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QUuid>

namespace visualis {

// Planning Center's length for the item in seconds (#562), as of the last import. 0 means none.
int importedSeconds(const ServiceItem &item);
// The item's planned length in seconds. This is the operator's length if there is one, otherwise
// Planning Center's, otherwise 0.
int plannedSeconds(const ServiceItem &item);

// The service item whose time is running (#562). Like LiveStageTimer (live/stagetimer.h), it stores
// its start time and not a reading. Nothing has to tick, and the time stays correct while the Mac
// sleeps and after a crash.
struct LiveItemTiming {
    Q_GADGET

public:
    QUuid item;
    QDateTime startedAt;      // UTC
    int plannedSeconds = 0;   // 0 for none

    bool isNull() const { return item.isNull(); }
    // The time the item has run, then its planned length, as in "3:10 / 5:00". Without a planned
    // length it is only "3:10". For a null timing it is "".
    Q_INVOKABLE QString text(const QDateTime &now) const;
    // Whether a timing from a crash journal can be correct. It must have started within the last day.
    bool canRestore(const QDateTime &now) const;

    bool operator==(const LiveItemTiming &) const = default;
};

// Decides whether an item that goes live starts its time from 0:00 or continues its earlier time.
class ItemClock
{
public:
    // `item` went live at `now`. If the operator goes back to an item less than a minute after
    // leaving it, its time continues and includes the time away. The items the operator went back
    // over then lose their times, so an accidental Next doesn't count.
    void enter(const ServiceItem &item, const QDateTime &now);
    // Takes `item`'s planned length if `item` is the one whose time is running.
    void updatePlanned(const ServiceItem &item);
    // Restores a crash journal's timing.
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

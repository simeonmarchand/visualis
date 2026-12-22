#pragma once

#include "live/savedlist.h"

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTime>
#include <QUuid>

#include <optional>

namespace visualis {

// One timer in the library's saved list (#372), such as "Sermon, 30:00". The operator starts it
// from the right rail, and the Timer boxes in stage templates show it.
struct StageTimer {
    enum class Kind {
        Countdown,   // counts down from `seconds`
        Until,       // counts down to `until`, a time of day
        CountUp
    };

    QUuid id;
    QString name;
    Kind kind = Kind::Countdown;
    // Fields that a kind doesn't use keep their defaults, as they do when the timer is read back.
    int seconds = 300;   // for a Countdown
    QTime until;         // for an Until: local time, in whole minutes
    QJsonObject extra;   // stored fields this version doesn't use, so saving the list keeps them

    // Whether `other` has the same kind, and the same duration or time of day.
    bool sameTiming(const StageTimer &other) const;
    bool operator==(const StageTimer &) const = default;
};

inline constexpr int kMaxStageTimerNameLength = 60;
inline constexpr int kMaxStageTimerSeconds = 24 * 60 * 60;

// The name as stored, which is trimmed. Returns nothing when it's empty or longer than
// kMaxStageTimerNameLength.
std::optional<QString> stageTimerName(const QString &name);
// "countdown", "until" or "count_up", as stored. Nothing for a name this version doesn't know.
QString stageTimerKindName(StageTimer::Kind kind);
std::optional<StageTimer::Kind> stageTimerKindFromName(const QString &name);
// What's wrong with the timer's duration or time of day, or "" when it can run.
QString stageTimerProblem(const StageTimer &timer);

// One timer as {"id", "name", "kind"} plus "seconds" or "until" and its `extra`. The crash journal
// uses this format too.
QJsonObject stageTimerToJson(const StageTimer &timer);
// Returns nothing for a timer that can't run as stored. `problem` says why.
std::optional<StageTimer> stageTimerFromJson(const QJsonValue &json, QString *problem);
// The saved list of stage timers, for savedlist.h and savedliststore.h.
const SavedListKind<StageTimer> &savedStageTimers();

// `ms` as "M:SS", or "H:MM:SS" from an hour up, in ASCII digits. A countdown rounds up, so it reads
// "0:00" when it reaches zero, and then continues with "-0:01". A count up rounds down.
QString formatReading(qint64 ms, bool countsDown);

// The timer that's up. It stores no reading. The text is calculated from the time at each draw, so
// it stays correct while the Mac sleeps and after a crash.
struct LiveStageTimer {
    Q_GADGET

public:
    StageTimer timer;   // without its `extra`
    QDateTime mark;     // UTC: when it reaches zero, or when a count up started
    std::optional<qint64> pausedMs;   // the reading while it's paused

    bool isNull() const { return timer.id.isNull(); }
    bool isPaused() const { return pausedMs.has_value(); }
    // A timer that counts to a time of day can't pause or restart, because the time of day it counts to
    // is fixed.
    bool canPause() const { return !isNull() && timer.kind != StageTimer::Kind::Until; }

    // The milliseconds left, negative past zero. For a count up, the milliseconds since it started.
    qint64 reading(const QDateTime &now) const;
    // The reading as the stage shows it, or "" when no timer is up.
    Q_INVOKABLE QString text(const QDateTime &now) const;

    // Whether a timer from a crash journal can be correct, which means its reading is a day or less.
    bool canRestore(const QDateTime &now) const;

    // This timer paused at `now`, or resumed from its reading at `now`. Returns the timer itself when
    // there is nothing to change.
    LiveStageTimer paused(const QDateTime &now) const;
    LiveStageTimer resumed(const QDateTime &now) const;

    bool operator==(const LiveStageTimer &) const = default;
};

// `timer` started at `now`, which is a local time. A timer that counts to a time of day uses the next
// one in now's time zone, or the last one if that was less than an hour ago. So a "10:00" timer
// started at 10:02 reads "-2:00".
LiveStageTimer startStageTimer(const StageTimer &timer, const QDateTime &now);

} // namespace visualis

#include "live/stagetimer.h"

#include <QTimeZone>

#include <algorithm>
#include <utility>

namespace visualis {

namespace {

constexpr std::pair<StageTimer::Kind, const char *> kKindNames[] = {
    {StageTimer::Kind::Countdown, "countdown"},
    {StageTimer::Kind::Until, "until"},
    {StageTimer::Kind::CountUp, "count_up"},
};
const QString kTimeFormat = QStringLiteral("HH:mm");

// How long after its time of day a timer still counts from that time, and not to the next day's.
constexpr int kLateStartSeconds = 60 * 60;

} // namespace

std::optional<QString> stageTimerName(const QString &name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > kMaxStageTimerNameLength)
        return std::nullopt;
    return trimmed;
}

QString stageTimerKindName(StageTimer::Kind kind)
{
    const auto found = std::find_if(std::cbegin(kKindNames), std::cend(kKindNames),
                                    [kind](const auto &k) { return k.first == kind; });
    return QLatin1StringView(found->second);
}

std::optional<StageTimer::Kind> stageTimerKindFromName(const QString &name)
{
    const auto found = std::find_if(std::cbegin(kKindNames), std::cend(kKindNames),
                                    [&name](const auto &k) { return name == QLatin1StringView(k.second); });
    return found == std::cend(kKindNames) ? std::nullopt : std::optional(found->first);
}

QString stageTimerProblem(const StageTimer &timer)
{
    if (timer.kind == StageTimer::Kind::Countdown && (timer.seconds < 1 || timer.seconds > kMaxStageTimerSeconds))
        return QStringLiteral("its duration isn't between 1 second and 24 hours");
    if (timer.kind == StageTimer::Kind::Until && !timer.until.isValid())
        return QStringLiteral("its time of day can't be read");
    return {};
}

bool StageTimer::sameTiming(const StageTimer &other) const
{
    return kind == other.kind && (kind != Kind::Countdown || seconds == other.seconds)
           && (kind != Kind::Until || until == other.until);
}

QJsonObject stageTimerToJson(const StageTimer &timer)
{
    QJsonObject o = timer.extra;
    o["id"] = timer.id.toString(QUuid::WithoutBraces);
    o["name"] = timer.name;
    o["kind"] = stageTimerKindName(timer.kind);
    if (timer.kind == StageTimer::Kind::Countdown)
        o["seconds"] = timer.seconds;
    else if (timer.kind == StageTimer::Kind::Until)
        o["until"] = timer.until.toString(kTimeFormat);
    return o;
}

std::optional<StageTimer> stageTimerFromJson(const QJsonValue &json, QString *problem)
{
    QJsonObject o = json.toObject();
    StageTimer timer;
    timer.id = QUuid::fromString(o.take("id").toString());
    const std::optional<QString> name = stageTimerName(o.take("name").toString());
    const QString kindName = o.take("kind").toString();
    const std::optional<StageTimer::Kind> kind = stageTimerKindFromName(kindName);
    if (timer.id.isNull())
        *problem = QStringLiteral("it has no id");
    else if (!name)
        *problem = QStringLiteral("its name is empty or too long");
    else if (!kind)
        *problem = QStringLiteral("this version doesn't know its kind, \"%1\"").arg(kindName);
    if (!problem->isEmpty())
        return std::nullopt;

    timer.name = *name;
    timer.kind = *kind;
    if (timer.kind == StageTimer::Kind::Countdown)
        timer.seconds = o.take("seconds").toInt();
    else if (timer.kind == StageTimer::Kind::Until)
        timer.until = QTime::fromString(o.take("until").toString(), kTimeFormat);
    *problem = stageTimerProblem(timer);
    if (!problem->isEmpty())
        return std::nullopt;
    timer.extra = o;
    return timer;
}

const SavedListKind<StageTimer> &savedStageTimers()
{
    static const SavedListKind<StageTimer> kind{QStringLiteral("stage_timers"), QStringLiteral("Stage timer"),
                                                QStringLiteral("stage timers"), stageTimerToJson, stageTimerFromJson};
    return kind;
}

QString formatReading(qint64 ms, bool countsDown)
{
    const bool over = countsDown && ms <= -1000;
    qint64 seconds = 0;
    if (over)
        seconds = -(ms / 1000);
    else if (ms > 0)
        seconds = countsDown ? (ms + 999) / 1000 : ms / 1000;

    const auto twoDigits = [](qint64 n) { return QString::number(n).rightJustified(2, u'0'); };
    const qint64 hours = seconds / 3600, minutes = seconds / 60 % 60;
    const QString text = hours > 0 ? QStringLiteral("%1:%2:%3").arg(QString::number(hours), twoDigits(minutes), twoDigits(seconds % 60))
                                   : QStringLiteral("%1:%2").arg(QString::number(minutes), twoDigits(seconds % 60));
    return over ? u'-' + text : text;
}

qint64 LiveStageTimer::reading(const QDateTime &now) const
{
    if (pausedMs)
        return *pausedMs;
    return timer.kind == StageTimer::Kind::CountUp ? mark.msecsTo(now) : now.msecsTo(mark);
}

QString LiveStageTimer::text(const QDateTime &now) const
{
    return isNull() ? QString() : formatReading(reading(now), timer.kind != StageTimer::Kind::CountUp);
}

bool LiveStageTimer::canRestore(const QDateTime &now) const
{
    constexpr qint64 kDayMs = 24 * 60 * 60 * 1000;
    if (isNull() || !mark.isValid())
        return false;
    const qint64 ms = reading(now);
    return ms >= -kDayMs && ms <= kDayMs;
}

LiveStageTimer LiveStageTimer::paused(const QDateTime &now) const
{
    LiveStageTimer t = *this;
    if (canPause())
        t.pausedMs = reading(now);
    return t;
}

LiveStageTimer LiveStageTimer::resumed(const QDateTime &now) const
{
    LiveStageTimer t = *this;
    if (pausedMs) {
        t.mark = now.toUTC().addMSecs(timer.kind == StageTimer::Kind::CountUp ? -*pausedMs : *pausedMs);
        t.pausedMs.reset();
    }
    return t;
}

LiveStageTimer startStageTimer(const StageTimer &timer, const QDateTime &now)
{
    LiveStageTimer live{timer, now.toUTC(), {}};
    live.timer.extra = {};
    if (timer.kind == StageTimer::Kind::Countdown)
        live.mark = live.mark.addSecs(timer.seconds);
    if (timer.kind != StageTimer::Kind::Until)
        return live;
    // Yesterday's time matters just after midnight.
    for (const int day : {-1, 0, 1}) {
        const QDateTime end(now.date().addDays(day), timer.until, now.timeRepresentation());
        live.mark = end.toUTC();
        if (end.secsTo(now) < kLateStartSeconds)
            break;
    }
    return live;
}

} // namespace visualis

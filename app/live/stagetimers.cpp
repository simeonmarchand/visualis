#include "live/stagetimers.h"

#include "template/template.h"

#include <QLocale>
#include <QQmlEngine>

using namespace visualis;

StageTimers::StageTimers(SongLibrary *songs, QObject *parent)
    : SavedListModelOf(songs, savedStageTimers(), parent)
{
}

StageTimers *StageTimers::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageTimers(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

QVariant StageTimers::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= items().size())
        return {};
    const StageTimer &t = items()[index.row()];
    switch (role) {
    case IdRole: return t.id.toString(QUuid::WithoutBraces);
    case NameRole: return t.name;
    case KindRole: return stageTimerKindName(t.kind);
    case SecondsRole: return t.seconds;
    case MinuteOfDayRole: return t.until.isValid() ? t.until.hour() * 60 + t.until.minute() : -1;
    case TimingTextRole:
        switch (t.kind) {
        case StageTimer::Kind::Countdown: return formatReading(qint64(t.seconds) * 1000, true);
        case StageTimer::Kind::Until: return tr("until %1").arg(formatClock(t.until, ClockFormat{true, true, false}, QLocale()));
        case StageTimer::Kind::CountUp: return tr("counts up");
        }
    }
    return {};
}

QHash<int, QByteArray> StageTimers::roleNames() const
{
    return {{IdRole, "timerId"}, {NameRole, "name"}, {KindRole, "kind"}, {SecondsRole, "seconds"},
            {MinuteOfDayRole, "minuteOfDay"}, {TimingTextRole, "timingText"}};
}

std::optional<StageTimer> StageTimers::edited(StageTimer timer, const QString &name, const QString &kind, int seconds,
                                              int minuteOfDay)
{
    const std::optional<QString> usableName = stageTimerName(name);
    const std::optional<StageTimer::Kind> usableKind = stageTimerKindFromName(kind);
    if (!usableName) {
        refuse(tr("A stage timer needs a name, up to %1 characters.").arg(kMaxStageTimerNameLength));
        return std::nullopt;
    }
    if (!usableKind) {
        refuse(tr("A stage timer can't count that way."));
        return std::nullopt;
    }
    timer.name = *usableName;
    timer.kind = *usableKind;
    // The fields this kind doesn't use aren't saved, so they return to their defaults here too.
    timer.seconds = timer.kind == StageTimer::Kind::Countdown ? seconds : StageTimer{}.seconds;
    timer.until = timer.kind == StageTimer::Kind::Until && minuteOfDay >= 0 ? QTime(minuteOfDay / 60, minuteOfDay % 60)
                                                                            : QTime();
    if (!stageTimerProblem(timer).isEmpty()) {
        refuse(timer.kind == StageTimer::Kind::Countdown ? tr("A countdown needs between 1 second and 24 hours.")
                                                         : tr("That isn't a time of day."));
        return std::nullopt;
    }
    return timer;
}

bool StageTimers::add(const QString &name, const QString &kind, int seconds, int minuteOfDay)
{
    const std::optional<StageTimer> timer =
        refresh() ? edited({.id = QUuid::createUuid()}, name, kind, seconds, minuteOfDay) : std::nullopt;
    return timer && commit(items() + QList<StageTimer>{*timer});
}

bool StageTimers::edit(const QString &id, const QString &name, const QString &kind, int seconds, int minuteOfDay)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    const StageTimer before = items()[row];
    const std::optional<StageTimer> timer = edited(before, name, kind, seconds, minuteOfDay);
    if (!timer)
        return false;
    QList<StageTimer> next = items();
    next[row] = *timer;
    if (!commit(next))
        return false;
    emit timerEdited(*timer, !timer->sameTiming(before));
    return true;
}

#include "live/stagetimers.h"

#include "library/songlibrary.h"
#include "live/savedliststore.h"
#include "template/template.h"

#include <QLocale>
#include <QLoggingCategory>
#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

Q_LOGGING_CATEGORY(lcStageTimers, "visualis.stagetimers")

StageTimers::StageTimers(SongLibrary *songs, QObject *parent)
    : QAbstractListModel(parent)
    , m_songs(songs)
{
    if (m_songs) {
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
            sync();
            setReport({});   // a reason belongs to the library it happened in
        });
        connect(m_songs, &SongLibrary::itemsImported, this, &StageTimers::sync);
    }
    sync();
}

StageTimers *StageTimers::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageTimers(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

Library *StageTimers::library() const
{
    return m_songs ? m_songs->library() : nullptr;
}

void StageTimers::sync()
{
    const Library *lib = library();
    const SavedList<StageTimer> saved = lib ? loadSavedList(*lib, savedStageTimers()) : SavedList<StageTimer>{};
    if (saved == m_saved)
        return;
    if (!saved.error.isEmpty())
        qCWarning(lcStageTimers).noquote() << saved.error;
    for (const QString &w : saved.warnings)
        qCWarning(lcStageTimers).noquote() << w;
    show(saved);
}

bool StageTimers::refresh()
{
    const Library *lib = library();
    if (!lib)
        return refuse(tr("The library isn't open, so stage timers can't be changed."));
    const SavedList<StageTimer> saved = loadSavedList(*lib, savedStageTimers());
    if (!saved.error.isEmpty()) {
        qCWarning(lcStageTimers).noquote() << saved.error;
        return refuse(saved.error);
    }
    if (saved != m_saved)
        show(saved);
    return true;
}

void StageTimers::show(const SavedList<StageTimer> &saved)
{
    const QString before = report();
    beginResetModel();
    m_saved = saved;
    endResetModel();
    emit timersChanged();
    if (report() != before)
        emit reportChanged();
}

int StageTimers::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(timers().size());
}

QVariant StageTimers::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= timers().size())
        return {};
    const StageTimer &t = timers()[index.row()];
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

void StageTimers::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}

bool StageTimers::refuse(const QString &why)
{
    setReport(why);
    return false;
}

qsizetype StageTimers::find(const QString &id)
{
    if (!refresh())
        return -1;
    const QUuid wanted = QUuid::fromString(id);
    const auto found = std::find_if(timers().cbegin(), timers().cend(), [&wanted](const StageTimer &t) { return t.id == wanted; });
    if (found != timers().cend())
        return found - timers().cbegin();
    refuse(tr("That stage timer is no longer in the list."));
    return -1;
}

std::optional<StageTimer> StageTimers::edited(StageTimer timer, const QString &name, const QString &kind, int seconds,
                                              int minuteOfDay)
{
    const std::optional<QString> usableName = stageTimerName(name);
    const std::optional<StageTimer::Kind> usableKind = stageTimerKindFromName(kind);
    if (!usableName || !usableKind) {
        refuse(tr("A stage timer needs a name, up to %1 characters.").arg(kMaxStageTimerNameLength));
        return std::nullopt;
    }
    timer.name = *usableName;
    timer.kind = *usableKind;
    // What this kind doesn't use isn't saved, so it goes back to its default here too.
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

bool StageTimers::commit(const QList<StageTimer> &next)
{
    // Every edit starts with refresh() or find(), so the library is open.
    if (const Library::WriteNow w = saveSavedList(*library(), savedStageTimers(), m_saved, next); !w.ok()) {
        return refuse(w.busy() ? tr("Couldn't save the stage timers: the library is in use by another program. Try again.")
                               : tr("Couldn't save the stage timers: %1").arg(w.error));
    }
    setReport({});
    SavedList<StageTimer> saved = m_saved;
    saved.items = next;
    show(saved);
    return true;
}

bool StageTimers::add(const QString &name, const QString &kind, int seconds, int minuteOfDay)
{
    const std::optional<StageTimer> timer =
        refresh() ? edited({.id = QUuid::createUuid()}, name, kind, seconds, minuteOfDay) : std::nullopt;
    return timer && commit(timers() + QList<StageTimer>{*timer});
}

bool StageTimers::edit(const QString &id, const QString &name, const QString &kind, int seconds, int minuteOfDay)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    const StageTimer before = timers()[row];
    const std::optional<StageTimer> timer = edited(before, name, kind, seconds, minuteOfDay);
    if (!timer)
        return false;
    QList<StageTimer> next = timers();
    next[row] = *timer;
    if (!commit(next))
        return false;
    emit timerEdited(*timer, !timer->sameTiming(before));
    return true;
}

bool StageTimers::move(const QString &id, int by)
{
    const qsizetype from = find(id);
    if (from < 0)
        return false;
    const qsizetype to = from + (by < 0 ? -1 : 1);
    if (by == 0 || to < 0 || to >= timers().size())
        return true;
    QList<StageTimer> next = timers();
    next.move(from, to);
    return commit(next);
}

bool StageTimers::remove(const QString &id)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    QList<StageTimer> next = timers();
    next.removeAt(row);
    return commit(next);
}

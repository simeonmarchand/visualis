#pragma once

#include "live/savedlistmodel.h"
#include "live/stagetimer.h"

#include <optional>

class QJSEngine;
class QQmlEngine;

// The library's saved stage timers (#372). LiveState holds the timer that's up, and livestateqml.h
// passes it this list.
class StageTimers
#ifdef Q_MOC_RUN
    : public SavedListModel   // see SavedListModelOf
#else
    : public SavedListModelOf<visualis::StageTimer>
#endif
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, KindRole, SecondsRole, MinuteOfDayRole, TimingTextRole };

    explicit StageTimers(SongLibrary *songs, QObject *parent = nullptr);
    static StageTimers *create(QQmlEngine *qml, QJSEngine *);

    const QList<visualis::StageTimer> &timers() const { return items(); }
    static int maxNameLength() { return visualis::kMaxStageTimerNameLength; }

    // The roles are timerId, name, kind, seconds, minuteOfDay and timingText. `kind` is "countdown",
    // "until" or "count_up". `minuteOfDay` counts from midnight, or is -1 for a timer with no time of
    // day. `timingText` is how the timer counts as the operator reads it, such as "5:00",
    // "until 10:00 AM" or "counts up".
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // A countdown uses only `seconds`, and an "until" timer only `minuteOfDay`.
    Q_INVOKABLE bool add(const QString &name, const QString &kind, int seconds, int minuteOfDay);
    Q_INVOKABLE bool edit(const QString &id, const QString &name, const QString &kind, int seconds, int minuteOfDay);

signals:
    // The operator edited `timer` here, and `newTiming` says whether that changed how it counts.
    // Another library's version of it isn't an edit.
    void timerEdited(const visualis::StageTimer &timer, bool newTiming);

private:
    // `timer` with these fields, or nothing, with the reason in `report`, when it couldn't run.
    std::optional<visualis::StageTimer> edited(visualis::StageTimer timer, const QString &name, const QString &kind,
                                               int seconds, int minuteOfDay);
};

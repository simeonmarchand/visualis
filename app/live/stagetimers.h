#pragma once

#include "live/stagetimer.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <optional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class Library;
}

// The library's saved stage timers (#372). The right rail lists and edits them. LiveState holds the
// timer that's up, and livestateqml.h passes it this list. It works like StageMessages.
class StageTimers : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ rowCount NOTIFY timersChanged)
    // Why the last edit failed, or why the saved list couldn't be read. The rail shows it.
    // It's empty after a successful edit.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, KindRole, SecondsRole, MinuteOfDayRole, TimingTextRole };

    explicit StageTimers(SongLibrary *songs, QObject *parent = nullptr);
    static StageTimers *create(QQmlEngine *qml, QJSEngine *);

    const QList<visualis::StageTimer> &timers() const { return m_saved.items; }
    QString report() const { return m_report.isEmpty() ? m_saved.error : m_report; }
    static int maxNameLength() { return visualis::kMaxStageTimerNameLength; }

    // One row per timer, in list order. `kind` is "countdown", "until" or "count_up". `minuteOfDay`
    // counts from midnight, or is -1 for a timer with no time of day. `timingText` is how the timer
    // counts as the operator reads it, such as "5:00", "until 10:00 AM" or "counts up".
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Each edit names its timer by id. It saves immediately and doesn't wait on another program's
    // lock. An edit that can't be made or saved changes nothing, returns false, and puts the reason
    // in `report`. Every edit fails this way while the saved list can't be read. A countdown uses
    // only `seconds`, and an "until" timer only `minuteOfDay`.
    Q_INVOKABLE bool add(const QString &name, const QString &kind, int seconds, int minuteOfDay);
    Q_INVOKABLE bool edit(const QString &id, const QString &name, const QString &kind, int seconds, int minuteOfDay);
    // Moves the timer up (-1) or down (1). Does nothing at either end.
    Q_INVOKABLE bool move(const QString &id, int by);
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE void clearReport() { setReport({}); }

signals:
    void timersChanged();
    // The operator edited `timer` here, and `newTiming` says whether that changed how it counts.
    // Another library's version of it isn't an edit.
    void timerEdited(const visualis::StageTimer &timer, bool newTiming);
    void reportChanged();

private:
    // Shows the open library's list, or why it can't be read.
    void sync();
    // Before an edit, picks up timers that an import or another program added. When the read fails,
    // refuses the edit, returns false and keeps the list as shown.
    bool refresh();
    // The row of the timer with this id. If there is none, refuses the edit and returns -1.
    qsizetype find(const QString &id);
    // `timer` with these fields, or nothing, with the reason in `report`, when it couldn't run.
    std::optional<visualis::StageTimer> edited(visualis::StageTimer timer, const QString &name, const QString &kind,
                                               int seconds, int minuteOfDay);
    // Saves `next` and shows it.
    bool commit(const QList<visualis::StageTimer> &next);
    void show(const visualis::SavedList<visualis::StageTimer> &saved);
    bool refuse(const QString &why);
    void setReport(const QString &why);
    visualis::Library *library() const;

    QPointer<SongLibrary> m_songs;
    visualis::SavedList<visualis::StageTimer> m_saved;   // as the library has it
    QString m_report;
};

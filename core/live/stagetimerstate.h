#pragma once

#include "live/stagetimer.h"

#include <QObject>

#include <functional>

namespace visualis {

// The stage timer that's up (#372). Only the Timer boxes in stage templates and {timer} in a stage
// message show it. Like the stage message (stagemessagestate.h), LiveState owns it but keeps it
// separate from the layers that the audience and livestream outputs draw. So clears, covers, slides
// and service changes don't affect it. Changes to it emit only its own changed().
//
// Nothing here counts, and nothing happens when a timer reaches zero. The code that draws the timer
// asks `live` for its text at that moment.
class StageTimerState : public QObject
{
    Q_OBJECT
    Q_PROPERTY(visualis::LiveStageTimer live READ live NOTIFY changed)
    // The id in the saved list and the name of the timer that's up. Both are empty when there is none.
    Q_PROPERTY(QString timerId READ timerId NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(bool paused READ isPaused NOTIFY changed)
    Q_PROPERTY(bool canPause READ canPause NOTIFY changed)
    // Whether the text changes by itself, so the code that draws it has to keep redrawing.
    Q_PROPERTY(bool counting READ isCounting NOTIFY changed)

public:
    explicit StageTimerState(QObject *parent = nullptr) : QObject(parent) {}

    // The library's saved list, which start() picks from. Setting it never changes the timer that's
    // up, for the reason StageMessageState::setSaved gives.
    void setSaved(const QList<StageTimer> &saved) { m_saved = saved; }
    // The operator edited `timer`. If it's up, the stage gets its new name. With `newTiming`, it also
    // starts again with the edited timing.
    void applyEdit(const StageTimer &timer, bool newTiming);

    // Each of these returns false and changes nothing when there is nothing to do.

    // Starts a timer from the list and replaces any other. Does nothing to a timer that's already up,
    // so a second click can't restart it.
    bool start(const QUuid &id);
    bool pause();
    bool resume();
    // Starts the timer that's up again from its beginning, even if it was paused. Not for a timer that
    // counts to a time of day: it has no beginning, and more than an hour late it would jump to
    // tomorrow.
    bool restart();
    bool clear();
    // Puts the crash journal's timer back up. The time the app was closed counts too. Refuses a timer
    // that is more than a day from its mark.
    bool restore(const LiveStageTimer &timer);

    const LiveStageTimer &live() const { return m_live; }
    QString timerId() const { return m_live.isNull() ? QString() : m_live.timer.id.toString(QUuid::WithoutBraces); }
    QString name() const { return m_live.timer.name; }
    bool isPaused() const { return m_live.isPaused(); }
    bool canPause() const { return m_live.canPause(); }
    bool isCounting() const { return !m_live.isNull() && !m_live.isPaused(); }

    // Replaces the Mac's clock, so tests don't have to wait. Returns a local time.
    void setClock(std::function<QDateTime()> now) { m_now = std::move(now); }

signals:
    void changed();

private:
    // Puts `timer` up. Returns false when it's what is already up.
    bool put(LiveStageTimer timer);

    std::function<QDateTime()> m_now = [] { return QDateTime::currentDateTime(); };
    QList<StageTimer> m_saved;
    LiveStageTimer m_live;
};

} // namespace visualis

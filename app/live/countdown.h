#pragma once

#include "live/awakeclock.h"

#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

// Counts down a length of time on a clock that stops while the computer sleeps.
class Countdown : public QObject
{
    Q_OBJECT

public:
    explicit Countdown(QObject *parent = nullptr);

    // Counts down from `ms`. If a countdown is already running, this restarts it.
    void start(qint64 ms);
    void stop();
    // Stays true after the time is over, until start() or stop().
    bool running() const { return m_since.has_value(); }
    // The time left in milliseconds, never below 0. It is 0 when the countdown isn't running.
    qint64 left() const;
    bool isOver() const { return running() && left() == 0; }
    // Replaces the clock, for tests.
    void setClock(std::function<qint64()> awakeMs) { m_clock = std::move(awakeMs); }

signals:
    // left(), rounded up to whole seconds, has changed.
    void ticked();
    // The time is over. Sent once for each start(), however late the timer fires.
    void over();

private:
    void timeout();
    // Waits for the next second, or for the end.
    void wait();

    std::function<qint64()> m_clock = awakeMs;
    std::optional<qint64> m_since;
    qint64 m_ms = 0;
    QTimer m_timer;
};

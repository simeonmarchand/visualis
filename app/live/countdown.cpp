#include "live/countdown.h"

#include <algorithm>

Countdown::Countdown(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &Countdown::timeout);
}

void Countdown::start(qint64 ms)
{
    m_ms = ms;
    m_since = m_clock();
    wait();
}

void Countdown::stop()
{
    m_since.reset();
    m_timer.stop();
}

qint64 Countdown::left() const
{
    return m_since ? std::max<qint64>(0, m_ms - (m_clock() - *m_since)) : 0;
}

void Countdown::wait()
{
    m_timer.start(int((left() - 1) % 1000 + 1));
}

void Countdown::timeout()
{
    // The timer can fire early, for example after the computer slept.
    if (left() == 0) {
        emit over();
        return;
    }
    wait();
    emit ticked();
}

#include "live/stagemessagestate.h"

#include <algorithm>

namespace visualis {

namespace {

// When a message shown now clears itself. Invalid for a message that doesn't clear itself.
QDateTime clearsAtFromNow(const StageMessage &message)
{
    return message.clearAfter > 0 ? QDateTime::currentDateTimeUtc().addSecs(message.clearAfter) : QDateTime();
}

} // namespace

StageMessageState::StageMessageState(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);   // a coarse one could clear seconds early
    connect(&m_timer, &QTimer::timeout, this, &StageMessageState::clear);
}

void StageMessageState::applyEdit(const StageMessage &message)
{
    if (m_live.isNull() || message.id != m_live.message.id)
        return;
    if (message.clearAfter != m_live.message.clearAfter) {
        put({message, clearsAtFromNow(message)});
    } else if (message.text != m_live.message.text) {
        m_live.message.text = message.text;
        emit changed();
    }
}

int StageMessageState::secondsLeft() const
{
    return m_timer.isActive() ? (m_timer.remainingTime() + 999) / 1000 : 0;
}

bool StageMessageState::show(const QUuid &id)
{
    const auto found = std::find_if(m_saved.cbegin(), m_saved.cend(),
                                    [&id](const StageMessage &m) { return m.id == id; });
    if (found == m_saved.cend())
        return false;
    put({*found, clearsAtFromNow(*found)});
    return true;
}

void StageMessageState::clear()
{
    if (!m_live.isNull())
        put({});
}

bool StageMessageState::restore(const LiveStageMessage &message)
{
    if (message.isNull() || message.hasRunOut(QDateTime::currentDateTimeUtc()))
        return false;
    LiveStageMessage restored = message;
    const QDateTime latest = clearsAtFromNow(message.message);
    // The time left is never longer than the message's own clear time. The Mac's clock may have
    // gone back since the journal was written.
    restored.clearsAt = latest.isValid() && restored.clearsAt.isValid() ? std::min(restored.clearsAt, latest) : latest;
    put(restored);
    return true;
}

void StageMessageState::put(LiveStageMessage message)
{
    message.message.extra = {};
    m_timer.stop();
    if (message.clearsAt.isValid())
        m_timer.start(std::max<qint64>(0, QDateTime::currentDateTimeUtc().msecsTo(message.clearsAt)));
    if (message == m_live)
        return;
    m_live = message;
    emit changed();
}

} // namespace visualis

#include "live/stagemessagestate.h"

#include <algorithm>

namespace visualis {

namespace {

// When a message shown now clears itself, or invalid for one that doesn't.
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

void StageMessageState::setSaved(const StageMessageList &saved)
{
    m_saved = saved;
    if (m_live.isNull())
        return;
    const auto found = std::find_if(saved.cbegin(), saved.cend(),
                                    [this](const StageMessage &m) { return m.id == m_live.message.id; });
    if (found == saved.cend() || *found == m_live.message)
        return;
    const QDateTime clearsAt = found->clearAfter == m_live.message.clearAfter ? m_live.clearsAt
                                                                             : clearsAtFromNow(*found);
    put({*found, clearsAt});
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
    if (message.isNull())
        return false;
    LiveStageMessage restored = message;
    const QDateTime latest = clearsAtFromNow(message.message);
    if (!latest.isValid() || !restored.clearsAt.isValid()) {
        restored.clearsAt = latest;
    } else {
        if (restored.clearsAt <= QDateTime::currentDateTimeUtc())
            return false;
        // The Mac's clock may have gone back since the journal was written.
        restored.clearsAt = std::min(restored.clearsAt, latest);
    }
    put(restored);
    return true;
}

void StageMessageState::put(const LiveStageMessage &message)
{
    m_timer.stop();
    if (message.clearsAt.isValid())
        m_timer.start(std::max<qint64>(0, QDateTime::currentDateTimeUtc().msecsTo(message.clearsAt)));
    if (message == m_live)
        return;
    m_live = message;
    emit changed();
}

} // namespace visualis

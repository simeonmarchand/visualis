#pragma once

#include "live/stagemessage.h"

#include <QObject>
#include <QTimer>

namespace visualis {

// The stage message that's up (#373), a line to the people on stage such as "Wrap up". Only the
// Message boxes in stage templates draw it. LiveState owns it but keeps it separate from the layers
// that the audience and livestream outputs draw. The message stays up when those layers are cleared
// or covered, and when the slide or service changes. Changes to it emit only its own changed().
class StageMessageState : public QObject
{
    Q_OBJECT
    // The text of the message that's up, its id in the saved list, and when it clears itself. These
    // are empty or invalid when there is none.
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(QString messageId READ messageId NOTIFY changed)
    Q_PROPERTY(QDateTime clearsAt READ clearsAt NOTIFY changed)

public:
    explicit StageMessageState(QObject *parent = nullptr);

    // The library's saved list, which the app passes in. An edit to the message that's up
    // reaches the stage, and a new clear time counts from the edit. A message removed from the
    // list stays up until it's cleared.
    void setSaved(const StageMessageList &saved);
    // Puts up a message from the list in place of any other. Showing the one that's already up
    // restarts its clear time. Returns false and changes nothing for an id that isn't in the list.
    bool show(const QUuid &id);
    void clear();
    // Puts the crash journal's message back up for the time it had left. Returns false and changes
    // nothing when the message is null or its time has run out.
    bool restore(const LiveStageMessage &message);

    const LiveStageMessage &live() const { return m_live; }
    QString text() const { return m_live.message.text; }
    QString messageId() const { return m_live.isNull() ? QString() : m_live.message.id.toString(QUuid::WithoutBraces); }
    QDateTime clearsAt() const { return m_live.clearsAt; }

signals:
    void changed();

private:
    // Puts `message` up and starts the timer for its clearsAt.
    void put(const LiveStageMessage &message);

    StageMessageList m_saved;
    LiveStageMessage m_live;
    QTimer m_timer;   // runs out at m_live.clearsAt
};

} // namespace visualis

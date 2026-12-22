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
    // The text of the message that's up and its id in the saved list. Both are empty when there is
    // none.
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(QString messageId READ messageId NOTIFY changed)

public:
    explicit StageMessageState(QObject *parent = nullptr);

    // The library's saved list, which show() picks from. Setting it never changes the message
    // that's up, because it's also set when another library opens, or this one is restored, and
    // that library can hold the same message with other wording.
    void setSaved(const StageMessageList &saved) { m_saved = saved; }
    // The operator edited `message`. If it's up, the edit reaches the stage. With `newClearTime`, its
    // clear time counts from the edit. Without it, the message that's up keeps the time it had left,
    // even if the saved one has another clear time because it came from another library.
    void applyEdit(const StageMessage &message, bool newClearTime);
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
    // The seconds until the message clears itself, rounded up, or 0 when it doesn't. This comes from
    // the timer that clears it, which a change to the Mac's clock doesn't move.
    Q_INVOKABLE int secondsLeft() const;

signals:
    void changed();

private:
    // Puts `message` up and starts the timer for its clearsAt.
    void put(LiveStageMessage message);

    StageMessageList m_saved;
    LiveStageMessage m_live;   // without the message's `extra`, which only the saved list needs
    QTimer m_timer;   // runs out at m_live.clearsAt
};

} // namespace visualis

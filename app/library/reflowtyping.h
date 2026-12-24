#pragma once

#include "library/edithistory.h"
#include "library/heldtyping.h"
#include "library/songeditor.h"

#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickTextDocument>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <optional>

// Handles the typing in Reflow's text field (#581). It saves or holds the typing after a pause, and keeps its
// undo steps. HeldTyping keeps the typing that can't be saved while its song is live.
class ReflowTyping : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    // The song editor that the field types into. The other properties are about its song.
    Q_PROPERTY(SongEditor *session MEMBER m_session REQUIRED)
    Q_PROPERTY(bool held READ held NOTIFY changed)
    // These are HeldTyping::summaryFor and messageFor. They are "" when nothing is held.
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    // Undo and Redo in Reflow. While typing is held, they undo and redo that typing, and Discard is one of
    // the steps. Otherwise they are the session's.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)

public:
    static constexpr int kPauseMs = 600;

    explicit ReflowTyping(QObject *parent = nullptr);
    // This is for tests, which create the object without QML.
    ReflowTyping(HeldTyping *heldTyping, SongEditor *session, QObject *parent = nullptr);

    void classBegin() override {}
    void componentComplete() override;

    bool held() const { return m_held && m_held->holds(m_from.songId); }
    QString summary() const { return m_held ? m_held->summaryFor(m_from.songId) : QString(); }
    QString message() const { return m_held ? m_held->messageFor(m_from.songId) : QString(); }
    bool canUndo() const;
    bool canRedo() const;

    // The text that the field shows. This is the held typing if there is any, or else the song's lyrics.
    Q_INVOKABLE QString text() const;
    // The operator typed, and the field now has `text`. ReflowTyping saves or holds it after a pause.
    Q_INVOKABLE void typed(const QString &text);
    // Saves or holds the typing now, without waiting for the pause.
    Q_INVOKABLE void settle();
    // Settles, and ends the undo step. The next typing starts a new one.
    Q_INVOKABLE void endTypingStep();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Calls HeldTyping::apply. If the song took the typing, this also clears the undo steps of the field's
    // own `document`, so Undo takes back the whole change.
    Q_INVOKABLE void apply(QQuickTextDocument *document = nullptr);
    Q_INVOKABLE void discard();

signals:
    void changed();
    void historyChanged();
    // The field should show `text` again.
    void textReset();

private:
    void follow(HeldTyping *heldTyping);
    void followSession();
    void take(const QString &text);
    void sessionTook(const QString &text);   // the field's text is the song's lyrics now
    void showStep(const QString &text);      // an undo or redo step
    bool sessionHasSong() const;

    QPointer<HeldTyping> m_held;
    SongEditor *m_session = nullptr;
    // The session's song when it was last read. New typing starts from it. `base` has its lyrics.
    HeldText m_from;
    QString m_clean;   // the field's text then, which can differ from the lyrics in its spacing
    std::optional<QString> m_pending;   // typed, waiting for the pause
    visualis::EditHistory<QString, int> m_history;
    QTimer m_pause;
};

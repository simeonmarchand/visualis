#pragma once

#include "library/edithistory.h"
#include "library/library.h"
#include "library/songeditor.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <optional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class LiveState;
}

// Reflow's typing (#581). Each pause in the typing saves the song, except while the save would change
// what's live (LiveDocument::editsReachLive). Then the typing is held for its song until the operator
// applies or discards it. The rules:
//  - A held song that stops being live is saved, even if another song is open in Reflow by then.
//  - If the song's lyrics changed underneath, the typing stays held until Apply or Discard. Nothing else
//    replaces the newer lyrics. Changes to the rest of the song, such as its credits, are kept.
//  - If the song was deleted, the typing stays until the operator copies or dismisses it.
//  - The app saves held typing when it quits, without changing the outputs.
//  - A small file keeps the held typing through a crash. Typing read from it isn't saved by itself until
//    its song has been live and no longer is.
class HeldTyping : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The song editor that Reflow types into. The properties below are about its song.
    Q_PROPERTY(SongEditor *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(bool held READ held NOTIFY changed)
    // Why the typing is held, in a few words for the bar and in full for its tooltip. "" when nothing is held.
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    // Undo and Redo in Reflow. While typing is held they step through it, and Discard is one of the
    // steps. Otherwise they are the session's.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    // About the first deleted song that has typing left, for a banner. "" for none.
    Q_PROPERTY(QString deletedMessage READ deletedMessage NOTIFY changed)

public:
    static constexpr int kPauseMs = 600;
    static constexpr int kRetryMs = 1000;   // while another program has the library busy

    explicit HeldTyping(visualis::LiveState *live, SongLibrary *songs, QObject *parent = nullptr);
    static HeldTyping *create(QQmlEngine *qml, QJSEngine *);

    // Next to the crash-recovery journal.
    static QString pathBeside(const QString &journalPath);
    // Reads the typing that the last run left in `path`, and keeps held typing there from now on. Without
    // this call, nothing is written.
    void start(const QString &path);
    // Quitting: saves what it can. The library's signals are off meanwhile, so LiveState never takes the
    // text and no output shows it on the way out. Typing that couldn't be saved stays in the file.
    void finish();

    SongEditor *session() const { return m_session; }
    void setSession(SongEditor *session);
    bool held() const { return shown() != nullptr; }
    QString summary() const;
    QString message() const { return held() ? messageFor(m_song) : QString(); }
    bool canUndo() const;
    bool canRedo() const;
    QString deletedMessage() const;

    // What Reflow's text field shows for the session's song: the held typing, else the song's lyrics.
    Q_INVOKABLE QString text() const;
    // The operator typed, and the field now has `text`. It is saved or held after a pause.
    Q_INVOKABLE void typed(const QString &text);
    // Saves or holds what was typed now, without waiting for the pause.
    Q_INVOKABLE void settle();
    // Settles, and ends the undo step. The next typing is a new one.
    Q_INVOKABLE void endTypingStep();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Whether song `songId` has typing held.
    Q_INVOKABLE bool holds(const QString &songId) const;
    // Why, as in `message`.
    Q_INVOKABLE QString messageFor(const QString &songId) const;
    // Saves song `songId`'s held typing, as one undo step if the session has the song. Returns false if
    // nothing was held or it couldn't be saved. It also returns false, and `message` says so, if the lyrics
    // turn out to have changed underneath. Applying again then replaces them.
    Q_INVOKABLE bool apply(const QString &songId);
    // Drops song `songId`'s held typing. Undo brings it back while the song stays open in the session.
    Q_INVOKABLE void discard(const QString &songId);
    // Clears a text field's own undo steps, so that after Apply, Undo takes back the whole change.
    Q_INVOKABLE void clearFieldUndo(QQuickTextDocument *document) const;
    // For the deleted song that `deletedMessage` names.
    Q_INVOKABLE void copyDeleted() const;
    Q_INVOKABLE void dismissDeleted();

signals:
    void sessionChanged();
    void changed();
    void historyChanged();
    // The text field should show `text` again.
    void textReset();

private:
    struct Entry {
        QString songId;
        QString title;
        QString folder;   // the library the song is in
        QString text;
        QString base;     // the song's lyrics when the typing began
        bool waits = false;       // from the last run, or refused by the library: only Apply saves it
        bool conflict = false;    // the song's lyrics aren't `base` any more
        bool deleted = false;
        bool inSession = false;   // the session has the text but the library doesn't yet
    };

    Entry *find(const QString &songId);
    const Entry *find(const QString &songId) const;
    const Entry *shown() const;   // the session's song's entry, if its typing is held
    void remove(const QString &songId);
    bool sessionHas(const QString &songId) const;
    bool reachesLive(const QString &songId) const;

    void followSession();
    void take(const QString &text);
    void applied(const QString &text);   // the field's text is the session's song now
    void showStep(const QString &text);   // an undo or redo step
    bool save(const QString &songId, bool replaceNewer, visualis::Library::Transaction::Lock lock);
    void checkLater(bool stored);
    void check();
    void checkStored();
    void saveDue(visualis::Library::Transaction::Lock lock);
    void readFile();
    void entriesChanged();   // writes the file, and signals

    QPointer<visualis::LiveState> m_live;
    QPointer<SongLibrary> m_songs;
    QPointer<SongEditor> m_session;
    QList<Entry> m_entries;

    // The session's song when it was last read: what new typing starts from.
    QString m_song;
    QString m_title;
    QString m_lyrics;
    QString m_clean;   // the field's text then, which can differ from m_lyrics in its spacing
    std::optional<QString> m_pending;   // typed, waiting for the pause
    visualis::EditHistory<QString, int> m_history;

    QTimer m_pause;
    QTimer m_check;   // queued, so a slide key is done before anything is saved
    QTimer m_retry;
    bool m_checkStored = false;
    QString m_path;
    QByteArray m_written;
    bool m_warnedWriteFailure = false;
};

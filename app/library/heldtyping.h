#pragma once

#include "library/heldtypingfile.h"
#include "library/library.h"
#include "library/songeditor.h"

#include <QList>
#include <QObject>
#include <QPointer>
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

// Typing in Reflow that isn't saved, because the save would change what's live (#581,
// LiveDocument::editsReachLive). Each song's typing waits here until the operator applies or discards it.
// ReflowTyping has the text field's side. The rules:
//  - A held song that stops being live is saved, even if another song is open in Reflow by then.
//  - If the song's lyrics changed underneath, the typing stays held until Apply or Discard. Nothing else
//    replaces the newer lyrics. Changes to the rest of the song, such as its credits, are kept.
//  - If the song was deleted, the typing stays until the operator copies or dismisses it.
//  - Typing belongs to its song's library. While another library is open, it waits unseen.
//  - The app saves held typing when it quits, without changing the outputs.
//  - A small file keeps the held typing through a crash. Typing read from it isn't saved by itself until
//    its song has been live and no longer is.
class HeldTyping : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // About the first deleted song that has typing left, for a banner. "" for none.
    Q_PROPERTY(QString deletedMessage READ deletedMessage NOTIFY changed)

public:
    static constexpr int kRetryMs = 1000;   // while another program has the library busy

    // Both outlive every call here. They are singletons of the same engine, and at quit the engine deletes
    // its windows first.
    HeldTyping(visualis::LiveState *live, SongLibrary *songs, QObject *parent = nullptr);
    static HeldTyping *create(QQmlEngine *qml, QJSEngine *);

    // Next to the crash-recovery journal.
    static QString pathBeside(const QString &journalPath);
    // Reads the typing that the last run left in `path`, and keeps held typing there from now on. Without
    // this call, nothing is written.
    void start(const QString &path);
    // Quitting: saves what it can. The library's signals are off meanwhile, so LiveState never takes the
    // text and no output shows it on the way out. Typing that couldn't be saved stays in the file.
    void finish();

    // For ReflowTyping. The session's song is saved through the session, as an undo step.
    void setSession(SongEditor *session);
    // The session opened another song, or this one has other lyrics now.
    void sessionReset();
    // Holds `typing`, or replaces the text held for its song. If the song isn't live, it's saved soon.
    void hold(const HeldText &typing);
    // Whether typing in this song has to be held.
    bool mustHold(const QString &songId) const;
    std::optional<QString> heldText(const QString &songId) const;
    // The operator typed the song's own lyrics again.
    void drop(const QString &songId);
    const SongLibrary *songLibrary() const { return m_songs; }

    // These are about songs of the open library.
    Q_INVOKABLE bool holds(const QString &songId) const;
    // Why the typing is held: a few words for the bar, and a full sentence.
    QString summaryFor(const QString &songId) const;
    Q_INVOKABLE QString messageFor(const QString &songId) const;
    // Saves song `songId`'s held typing. Returns false if nothing was held or it isn't saved. A session that
    // can't save it yet keeps it as it does any edit, and shows why. If the lyrics turn out to have changed
    // underneath, `messageFor` says so and nothing is replaced. Applying again then replaces them.
    Q_INVOKABLE bool apply(const QString &songId);
    Q_INVOKABLE void discard(const QString &songId);

    QString deletedMessage() const;
    // For the deleted song that `deletedMessage` names.
    Q_INVOKABLE void copyDeleted() const;
    Q_INVOKABLE void dismissDeleted();

signals:
    void changed();
    // Typing that hasn't paused yet is wanted here now.
    void settleWanted();
    // The session's song has `text` as its lyrics now. Its typing isn't held any more.
    void sessionTook(const QString &text);
    // Song `songId`'s typing was dropped, and its lyrics stay as they are.
    void discarded(const QString &songId);

private:
    // The library's copy of the song, compared with the lyrics that the typing began from.
    enum class Stored { Same, Changed, Deleted };
    struct Entry {
        HeldText typing;
        Stored stored = Stored::Same;
        bool waits = false;       // from the last run, or refused by the library: only Apply saves it
        bool inSession = false;   // the session has the text but the library doesn't yet
    };

    // The entry for a song of library `folder`, or of the open library.
    Entry *find(const QString &songId, const QString &folder);
    const Entry *find(const QString &songId) const;
    const Entry *firstDeleted() const;
    void remove(const QString &songId, const QString &folder);
    bool savesItself(const Entry &e) const;
    bool sessionHas(const QString &songId) const;
    bool save(const QString &songId, bool replaceNewer, visualis::Library::Transaction::Lock lock);
    void saveDue(visualis::Library::Transaction::Lock lock);
    void nameUnsaved(QStringList *busy, QStringList *unapplied);
    void checkLater(bool stored);
    void check();
    void checkStored();
    void entriesChanged();   // writes the file, and signals

    visualis::LiveState *const m_live;
    SongLibrary *const m_songs;
    QPointer<SongEditor> m_session;
    QList<Entry> m_entries;
    QTimer m_check;   // queued, so a slide key is done before anything is saved
    QTimer m_retry;
    bool m_checkStored = false;
    QString m_path;
    QList<HeldText> m_written;   // what the file has
    bool m_warnedWriteFailure = false;
};

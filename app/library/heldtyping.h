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

// Holds typing in Reflow that isn't saved, because the save would change what's live (#581,
// LiveDocument::editsReachLive). Each song's typing stays here until the operator applies or discards it.
// ReflowTyping handles the text field. The rules:
//  - When a held song stops being live, the app saves it, even if another song is open in Reflow by then.
//  - If the song's lyrics changed after the typing began, the typing stays held until Apply or Discard. Only
//    Apply replaces the newer lyrics. Changes to the rest of the song, such as its credits, are kept.
//  - If the song was deleted, the typing stays until the operator copies or dismisses it.
//  - Only a retry from here saves typing that a busy library didn't take, because by then the song can be live.
//  - Typing belongs to its song's library. While another library is open, the typing is kept but not shown.
//    If its library's folder is gone when a library opens, it goes to this one if the song is here. Otherwise
//    the operator can copy or dismiss it.
//  - The app saves held typing when it quits, without changing the outputs.
//  - A small file keeps the held typing through a crash. The app doesn't save typing read from that file by
//    itself until the song has been live and no longer is.
class HeldTyping : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The banner's message about the first typing whose song is gone. It is "" if there is none.
    Q_PROPERTY(QString deletedMessage READ deletedMessage NOTIFY changed)

public:
    static constexpr int kRetryMs = 1000;   // while another program has the library busy

    // Both outlive every call here. They are singletons of the same engine, and at quit the engine deletes
    // its windows first.
    HeldTyping(visualis::LiveState *live, SongLibrary *songs, QObject *parent = nullptr);
    static HeldTyping *create(QQmlEngine *qml, QJSEngine *);

    // The file is next to the crash-recovery journal.
    static QString pathBeside(const QString &journalPath);
    // Reads the typing that the last run left in `path`, and writes held typing there from now on. Without
    // this call, HeldTyping writes nothing.
    void start(const QString &path);
    // Saves what it can when the app quits. The library's signals are off meanwhile, so LiveState never takes
    // the text and no output shows it before the app closes. Typing that couldn't be saved stays in the file.
    void finish();

    // For ReflowTyping. The session's song is saved through the session, as an undo step.
    void setSession(SongEditor *session);
    // The session opened another song, or the lyrics of this one changed.
    void sessionReset();
    // Holds `typing`, or replaces the typing held for its song. If the song isn't live, the app saves it soon.
    void hold(const HeldText &typing);
    // The library didn't take the typing held for this song. If it was busy, it's tried again.
    void notSaved(const QString &songId, const visualis::SongStore::Result &result);
    // Whether typing in this song has to be held.
    bool mustHold(const QString &songId) const;
    std::optional<HeldText> heldTyping(const QString &songId) const;
    // The operator typed the song's own lyrics again.
    void drop(const QString &songId);
    const SongLibrary *songLibrary() const { return m_songs; }

    // These are about songs of the open library.
    Q_INVOKABLE bool holds(const QString &songId) const;
    // Why the typing is held. One is a few words for the bar, and the other is a full sentence.
    QString summaryFor(const QString &songId) const;
    Q_INVOKABLE QString messageFor(const QString &songId) const;
    // Why the library didn't take the typing, or "".
    QString problemFor(const QString &songId) const;
    // Names the newer lyrics that `messageFor` tells about now. It is 0 if the lyrics haven't changed.
    Q_INVOKABLE int changeFor(const QString &songId) const;
    // Saves song `songId`'s held typing. Returns false if nothing was held or it isn't saved yet. `seen` is
    // the changeFor that the operator was shown when they chose Apply. Newer lyrics are replaced only if
    // they are still that change. Otherwise the typing stays held, and `messageFor` says so. If the library is
    // busy, the save is tried again under the same rule.
    Q_INVOKABLE bool apply(const QString &songId, int seen);
    // Takes back an Apply that a busy library hasn't taken yet. The typing stays held.
    Q_INVOKABLE void withdrawApply(const QString &songId);
    Q_INVOKABLE void discard(const QString &songId);

    QString deletedMessage() const;
    // These are for the deleted song that `deletedMessage` names.
    Q_INVOKABLE void copyDeleted() const;
    Q_INVOKABLE void dismissDeleted();

signals:
    void changed();
    // Asks for the typing that is still waiting for the pause.
    void settleWanted();
    // The session's song now has `text` as its lyrics. Its typing is no longer held.
    void sessionTook(const QString &text);
    // Typing for song `songId` came from the file, or from a library whose folder is gone.
    void found(const QString &songId);
    // Song `songId`'s typing was discarded, and its lyrics stay as they are.
    void discarded(const QString &songId);

private:
    // How the library's copy of the song compares with the lyrics that the typing began from.
    enum class Stored { Same, Changed, Deleted };
    struct Entry {
        HeldText typing;
        Stored stored = Stored::Same;
        QString newer;     // the song's lyrics, when `stored` is Changed
        int change = 0;    // see changeFor
        bool waits = false;     // from the last run, or refused by the library: only Apply saves it
        bool applied = false;   // the operator chose Apply, and a busy library hasn't taken it yet
        int seen = 0;           // the change that Apply can replace
        bool busy = false;      // the last save found the library busy
        QString refusal;        // why the library refused the last save
    };

    // The entry for a song of library `folder`, or of the open library.
    Entry *find(const QString &songId, const QString &folder);
    const Entry *find(const QString &songId) const;
    const Entry *firstDeleted() const;
    void remove(const QString &songId, const QString &folder);
    bool savesItself(const Entry &e) const;
    bool triesToSave(const Entry &e) const;   // now, as far as the library lets it
    bool sessionHas(const QString &songId) const;
    void compare(Entry &e, const QString &lyrics);
    bool save(const QString &songId, visualis::Library::Transaction::Lock lock);
    void adoptOrphans();
    void saveDue(visualis::Library::Transaction::Lock lock);
    void nameUnsaved(QStringList *busy, QStringList *unapplied);
    void nameHeld(QHash<QUuid, QString> *unsaved);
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
    bool m_checkFolders = true;   // since a library opened
    int m_changes = 0;
    QString m_path;
    std::optional<QList<HeldText>> m_written;   // what the file has
    bool m_warnedWriteFailure = false;
};

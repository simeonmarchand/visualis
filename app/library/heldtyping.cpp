#include "library/heldtyping.h"

#include "library/grouplibrary.h"
#include "library/songlibrary.h"
#include "live/livedocument.h"
#include "live/livestate.h"
#include "song/songtext.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QSignalBlocker>

#include <algorithm>
#include <utility>

using namespace visualis;

Q_LOGGING_CATEGORY(lcHeldTyping, "visualis.songs.heldtyping")

HeldTyping::HeldTyping(LiveState *live, SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_live(live)
    , m_songs(songs)
{
    m_check.setSingleShot(true);
    m_check.setInterval(0);
    connect(&m_check, &QTimer::timeout, this, &HeldTyping::check);
    m_retry.setSingleShot(true);
    m_retry.setInterval(kRetryMs);
    connect(&m_retry, &QTimer::timeout, this, &HeldTyping::check);
    connect(live, &LiveState::changed, this, [this] { checkLater(false); });
    connect(songs, &SongLibrary::storedSongsChanged, this, [this] { checkLater(true); });
    connect(songs, &SongLibrary::libraryChanged, this, [this] { m_checkFolders = true; });   // checked with the songs
    connect(songs, &SongLibrary::heldEditsWanted, this, &HeldTyping::nameUnsaved);
    connect(songs, &SongLibrary::unsavedEditsWanted, this, &HeldTyping::nameHeld);
}

HeldTyping *HeldTyping::create(QQmlEngine *qml, QJSEngine *)
{
    return new HeldTyping(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                          qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void HeldTyping::setSession(SongEditor *session)
{
    m_session = session;
    if (session)
        sessionReset();
}

void HeldTyping::sessionReset()
{
    if (Entry *e = find(m_session->songId(), m_songs->folder()))
        compare(*e, m_session->lyrics());
    checkLater(true);
    entriesChanged();
}

HeldTyping::Entry *HeldTyping::find(const QString &songId, const QString &folder)
{
    const auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](const Entry &e) {
        return e.typing.songId == songId && e.typing.folder == folder;
    });
    return it == m_entries.end() ? nullptr : &*it;
}

const HeldTyping::Entry *HeldTyping::find(const QString &songId) const
{
    return const_cast<HeldTyping *>(this)->find(songId, m_songs->folder());
}

const HeldTyping::Entry *HeldTyping::firstDeleted() const
{
    const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(),
                                 [](const Entry &e) { return e.stored == Stored::Deleted; });
    return it == m_entries.cend() ? nullptr : &*it;
}

void HeldTyping::remove(const QString &songId, const QString &folder)
{
    const auto isIt = [&](const Entry &e) { return e.typing.songId == songId && e.typing.folder == folder; };
    if (m_entries.removeIf(isIt) > 0)
        entriesChanged();
}

// Whether the app saves the typing without asking the operator once its song isn't live.
bool HeldTyping::savesItself(const Entry &e) const
{
    return e.typing.folder == m_songs->folder() && e.stored == Stored::Same && !e.waits;
}

bool HeldTyping::triesToSave(const Entry &e) const
{
    return e.applied || (savesItself(e) && !LiveDocument::editsReachLive(*m_live, e.typing.songId));
}

bool HeldTyping::sessionHas(const QString &songId) const
{
    return m_session && m_session->loaded() && m_session->songId() == songId;
}

bool HeldTyping::mustHold(const QString &songId) const
{
    return holds(songId) || LiveDocument::editsReachLive(*m_live, songId);
}

void HeldTyping::hold(const HeldText &typing)
{
    Entry *e = find(typing.songId, typing.folder);
    if (!e) {
        m_entries << Entry{};
        e = &m_entries.last();
    }
    e->typing = typing;
    e->waits = e->applied = false;   // the operator chose Apply for the text before
    e->busy = false;
    e->refusal.clear();
    if (sessionHas(typing.songId) && typing.folder == m_songs->folder())
        compare(*e, m_session->lyrics());
    entriesChanged();
    checkLater(false);
}

void HeldTyping::notSaved(const QString &songId, const SongStore::Result &result)
{
    Entry *e = find(songId, m_songs->folder());
    if (!e)
        return;
    e->busy = result.busy;
    if (result.busy) {
        m_retry.start();
    } else {
        e->refusal = QStringLiteral("Couldn't save: %1").arg(result.error);
        e->applied = false;
        e->waits = true;
        qCWarning(lcHeldTyping).noquote()
            << QStringLiteral("the held typing in \"%1\" was not saved: %2").arg(e->typing.title, result.error);
    }
    entriesChanged();
}

// Notes whether the song's lyrics are still the ones that the typing began from.
void HeldTyping::compare(Entry &e, const QString &lyrics)
{
    if (lyrics == e.typing.base) {
        e.stored = Stored::Same;
        e.change = 0;
    } else if (e.stored != Stored::Changed || e.newer != lyrics) {
        e.stored = Stored::Changed;
        e.newer = lyrics;
        e.change = ++m_changes;
    }
}

std::optional<HeldText> HeldTyping::heldTyping(const QString &songId) const
{
    return holds(songId) ? std::optional(find(songId)->typing) : std::nullopt;
}

bool HeldTyping::holds(const QString &songId) const
{
    const Entry *e = find(songId);
    return e && e->stored != Stored::Deleted;
}

// This is short enough for the smallest window.
QString HeldTyping::summaryFor(const QString &songId) const
{
    if (!holds(songId))
        return {};
    if (find(songId)->stored == Stored::Changed)
        return QStringLiteral("Song changed elsewhere");
    return LiveDocument::editsReachLive(*m_live, songId) && problemFor(songId).isEmpty()
               ? QStringLiteral("Changes not on screen")
               : QStringLiteral("Changes not saved");
}

QString HeldTyping::messageFor(const QString &songId) const
{
    if (!holds(songId))
        return {};
    if (find(songId)->stored == Stored::Changed)
        return QStringLiteral("The song's lyrics changed since you typed. Apply replaces them with yours.");
    if (const QString problem = problemFor(songId); !problem.isEmpty())
        return problem;
    return LiveDocument::editsReachLive(*m_live, songId) ? QStringLiteral("The audience doesn't see your changes yet.")
                                                         : QStringLiteral("Your changes aren't saved yet.");
}

QString HeldTyping::problemFor(const QString &songId) const
{
    if (!holds(songId))
        return {};
    const Entry *e = find(songId);
    // Once the song is live, nothing is tried until the operator chooses Apply.
    if (e->busy && triesToSave(*e))
        return QStringLiteral("Not saved yet: the library is in use by another program. Trying again.");
    return e->refusal;
}

int HeldTyping::changeFor(const QString &songId) const
{
    return holds(songId) ? find(songId)->change : 0;
}

QString HeldTyping::deletedMessage() const
{
    const Entry *e = firstDeleted();
    if (!e)
        return {};
    return (e->typing.folder == m_songs->folder()
                ? QStringLiteral("\"%1\" was deleted with typing in Reflow that wasn't applied.")
                : QStringLiteral("Typing in Reflow for \"%1\" wasn't applied, and its library's folder is gone."))
        .arg(e->typing.title);
}

void HeldTyping::copyDeleted() const
{
    if (const Entry *e = firstDeleted())
        QGuiApplication::clipboard()->setText(e->typing.text);
}

void HeldTyping::dismissDeleted()
{
    if (const Entry *e = firstDeleted()) {
        const HeldText typing = e->typing;
        remove(typing.songId, typing.folder);
    }
}

bool HeldTyping::apply(const QString &songId, int seen)
{
    emit settleWanted();
    if (!holds(songId))
        return false;
    Entry *e = find(songId, m_songs->folder());
    e->applied = true;
    e->seen = seen;
    return save(songId, Library::Transaction::Lock::NowOrBusy);
}

void HeldTyping::withdrawApply(const QString &songId)
{
    if (!holds(songId))
        return;
    find(songId, m_songs->folder())->applied = false;
    entriesChanged();
}

void HeldTyping::drop(const QString &songId)
{
    if (holds(songId))
        remove(songId, m_songs->folder());
}

void HeldTyping::discard(const QString &songId)
{
    emit settleWanted();
    if (!holds(songId))
        return;
    remove(songId, m_songs->folder());
    emit discarded(songId);
}

// Replaces newer lyrics only if the operator chose Apply after they were told about them.
bool HeldTyping::save(const QString &songId, Library::Transaction::Lock lock)
{
    const QString folder = m_songs->folder();
    const bool open = sessionHas(songId);
    if (open)
        m_session->refreshFromLibrary();   // can come back through sessionReset
    Entry *e = find(songId, folder);
    if (!e || !m_songs->library())
        return false;
    const std::optional<Song> stored = m_songs->loadSong(QUuid::fromString(songId));
    if (!stored) {
        e->stored = Stored::Deleted;
        e->applied = false;
        entriesChanged();
        return false;
    }
    // The session can hold an edit that it hasn't saved yet because the library is busy.
    compare(*e, open ? m_session->lyrics() : lyricsText(*stored));
    if (e->stored == Stored::Changed && !(e->applied && e->seen == e->change)) {
        e->applied = false;
        entriesChanged();
        return false;
    }
    const HeldText typing = e->typing;
    SongStore::Result r;
    if (open) {
        m_session->endTypingStep();
        r = m_session->saveLyrics(typing.text, lock);
        m_session->endTypingStep();
    } else {
        LyricsEdit edit = applyLyricsText(*stored, typing.text, m_songs->groupLibrary()->groups());
        r = m_songs->saveSong(edit.song, lock);
        for (const QString &w : r.ok ? edit.warnings : QStringList())
            qCWarning(lcHeldTyping).noquote() << QStringLiteral("\"%1\": %2").arg(typing.title, w);
    }
    if (!r.ok) {
        notSaved(songId, r);
        return false;
    }
    remove(songId, folder);
    if (open)
        emit sessionTook(typing.text);
    return true;
}

void HeldTyping::checkLater(bool stored)
{
    if (m_entries.isEmpty())
        return;
    m_checkStored |= stored;
    m_check.start();
}

void HeldTyping::check()
{
    if (!m_songs->library())
        return;   // storedSongsChanged checks again once one opens
    if (std::exchange(m_checkStored, false))
        checkStored();
    saveDue(Library::Transaction::Lock::NowOrBusy);
}

// When a library opens, typing whose own library's folder is gone goes to the open one if the song is here,
// where it waits for Apply. Otherwise the banner offers it. A folder that is only elsewhere stays alone.
void HeldTyping::adoptOrphans()
{
    QStringList adopted;
    for (Entry &e : m_entries) {
        if (e.typing.folder == m_songs->folder())
            continue;
        e.stored = Stored::Same;
        if (QDir(e.typing.folder).exists())
            continue;
        // If the song has typing here too, one song can't have both.
        if (find(e.typing.songId) || !m_songs->loadSong(QUuid::fromString(e.typing.songId))) {
            e.stored = Stored::Deleted;
        } else {
            e.typing.folder = m_songs->folder();
            e.waits = true;
            adopted << e.typing.songId;
        }
    }
    for (const QString &songId : std::as_const(adopted))
        emit found(songId);
}

// Compares each held song of the open library with the library's copy.
void HeldTyping::checkStored()
{
    if (std::exchange(m_checkFolders, false))
        adoptOrphans();
    if (m_session && find(m_session->songId()))
        m_session->refreshFromLibrary();   // so Reflow shows the lyrics that the audience sees
    QStringList done;
    for (Entry &e : m_entries) {
        if (e.typing.folder != m_songs->folder())
            continue;
        const std::optional<Song> song = m_songs->loadSong(QUuid::fromString(e.typing.songId));
        if (!song) {
            e.stored = Stored::Deleted;
            continue;
        }
        const QString now = sessionHas(e.typing.songId) ? m_session->lyrics() : lyricsText(*song);
        compare(e, now);
        if (e.stored == Stored::Changed
            && lyricsText(applyLyricsText(*song, e.typing.text, m_songs->groupLibrary()->groups()).song) == now)
            done << e.typing.songId;   // the song has the typing already
    }
    m_entries.removeIf([&](const Entry &e) {
        return e.typing.folder == m_songs->folder() && done.contains(e.typing.songId);
    });
    entriesChanged();
    for (const QString &songId : std::as_const(done))
        emit discarded(songId);
}

void HeldTyping::saveDue(Library::Transaction::Lock lock)
{
    QStringList due;
    for (Entry &e : m_entries) {
        if (e.applied)
            due << e.typing.songId;
        else if (e.typing.folder == m_songs->folder() && LiveDocument::editsReachLive(*m_live, e.typing.songId))
            e.waits = false;   // once it's no longer live, it's saved
        else if (savesItself(e))
            due << e.typing.songId;
    }
    for (const QString &songId : std::as_const(due))
        save(songId, lock);
    emit changed();   // the messages say whether the song is live
}

// Runs before the library closes for a restore or another library (SongLibrary::heldEditsWanted). It saves
// the typing that the rules allow and names the other songs, so the operator can apply their typing first.
void HeldTyping::nameUnsaved(QStringList *busy, QStringList *unapplied)
{
    emit settleWanted();
    if (m_songs->library()) {
        checkStored();
        saveDue(Library::Transaction::Lock::NowOrBusy);
    }
    for (const Entry &e : std::as_const(m_entries)) {
        // No backup can include a deleted song's typing. Its banner stays until the operator dismisses it.
        if (e.typing.folder != m_songs->folder() || e.stored == Stored::Deleted)
            continue;
        *(triesToSave(e) ? busy : unapplied) << e.typing.title;
    }
}

// Runs before an export (SongLibrary::unsavedEditsWanted). Settling saves the typing if its song isn't live.
// If the song is live, settling holds the typing. Typing that is already held stays held.
void HeldTyping::nameHeld(QHash<QUuid, QString> *unsaved)
{
    emit settleWanted();
    for (const Entry &e : std::as_const(m_entries)) {
        if (e.typing.folder == m_songs->folder() && e.stored != Stored::Deleted)
            unsaved->insert(QUuid::fromString(e.typing.songId), QStringLiteral("Song \"%1\"").arg(e.typing.title));
    }
}

QString HeldTyping::pathBeside(const QString &journalPath)
{
    return QFileInfo(journalPath).absoluteDir().filePath(QStringLiteral("held-typing.json"));
}

void HeldTyping::start(const QString &path)
{
    const HeldTypingFile file = readHeldTyping(path);
    if (!file.error.isEmpty()) {
        // Keeps a copy aside, because the next write replaces the file.
        const QString aside = path + QStringLiteral(".unreadable");
        QFile::remove(aside);
        const bool kept = QFile::copy(path, aside);
        if (kept && file.songs.isEmpty())
            QFile::remove(path);   // or each start would copy it again
        qCWarning(lcHeldTyping).noquote() << QStringLiteral("held typing from the last run wasn't all read: %1%2")
                                                 .arg(file.error, kept ? QStringLiteral("; the file is kept as ") + aside : QString());
    }
    for (const HeldText &typing : file.songs) {
        if (!find(typing.songId, typing.folder))
            m_entries << Entry{.typing = typing, .waits = true};
    }
    m_path = path;
    m_written = file.songs;
    connect(qApp, &QCoreApplication::aboutToQuit, this, &HeldTyping::finish);
    entriesChanged();
    checkLater(true);
    for (const HeldText &typing : file.songs)
        emit found(typing.songId);
}

void HeldTyping::finish()
{
    emit settleWanted();
    disconnect(m_live, nullptr, this, nullptr);
    if (m_songs->library()) {
        const QSignalBlocker quiet(m_songs);
        QStringList due;
        for (const Entry &e : std::as_const(m_entries)) {
            if (savesItself(e) || e.applied)
                due << e.typing.songId;
        }
        // The outputs close too, so this can wait for another program, as SongEditor's last save does.
        for (const QString &songId : std::as_const(due))
            save(songId, Library::Transaction::Lock::Wait);
    }
    m_check.stop();
    m_retry.stop();
    for (const Entry &e : std::as_const(m_entries)) {
        qCWarning(lcHeldTyping).noquote()
            << QStringLiteral("typing held in \"%1\" isn't saved; it's kept for the next start").arg(e.typing.title);
    }
}

void HeldTyping::entriesChanged()
{
    emit changed();
    if (m_path.isEmpty())
        return;
    QList<HeldText> songs;
    for (const Entry &e : std::as_const(m_entries))
        songs << e.typing;
    if (m_written == songs)
        return;
    if (const QString error = writeHeldTyping(m_path, songs); !error.isEmpty() && !m_warnedWriteFailure) {
        // This only matters after a crash. The typing is still held.
        m_warnedWriteFailure = true;
        qCWarning(lcHeldTyping).noquote() << "can't write" << m_path << ":" << error;
    } else if (error.isEmpty()) {
        m_written = songs;
    }
}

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
    connect(songs, &SongLibrary::heldEditsWanted, this, &HeldTyping::nameUnsaved);
}

HeldTyping *HeldTyping::create(QQmlEngine *qml, QJSEngine *)
{
    return new HeldTyping(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                          qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void HeldTyping::setSession(SongEditor *session)
{
    if (m_session)
        disconnect(m_session, nullptr, this, nullptr);
    m_session = session;
    if (!session)
        return;
    connect(session, &SongEditor::heldEditSaved, this, [this] {
        const QString songId = m_session->songId();
        if (const Entry *e = find(songId); e && e->inSession)
            remove(songId, m_songs->folder());
    });
    sessionReset();
}

void HeldTyping::sessionReset()
{
    const QString songId = m_session->songId(), lyrics = m_session->lyrics();
    // An undo took the session back to the lyrics before an edit that it couldn't save.
    if (const Entry *e = find(songId); e && e->inSession && e->typing.base == lyrics)
        remove(songId, m_songs->folder());
    for (Entry &e : m_entries) {
        const bool here = e.typing.songId == songId && e.typing.folder == m_songs->folder();
        if (here) {
            e.stored = e.typing.base == lyrics ? Stored::Same : Stored::Changed;
        } else if (e.inSession) {   // the session left without saving it
            e.inSession = false;
            e.waits = true;
        }
    }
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
    const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [this](const Entry &e) {
        return e.stored == Stored::Deleted && e.typing.folder == m_songs->folder();
    });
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
    return e.typing.folder == m_songs->folder() && e.stored == Stored::Same && !e.waits && !e.inSession;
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
    if (Entry *e = find(typing.songId, typing.folder); e && !e->inSession) {
        e->typing.text = typing.text;
        e->waits = false;
    } else {
        remove(typing.songId, typing.folder);   // the session's, which this follows
        m_entries << Entry{.typing = typing};
    }
    entriesChanged();
    checkLater(false);
}

std::optional<QString> HeldTyping::heldText(const QString &songId) const
{
    return holds(songId) ? std::optional(find(songId)->typing.text) : std::nullopt;
}

bool HeldTyping::holds(const QString &songId) const
{
    const Entry *e = find(songId);
    return e && !e->inSession && e->stored != Stored::Deleted;
}

// This is short enough for the smallest window.
QString HeldTyping::summaryFor(const QString &songId) const
{
    if (!holds(songId))
        return {};
    if (find(songId)->stored == Stored::Changed)
        return QStringLiteral("Song changed elsewhere");
    return LiveDocument::editsReachLive(*m_live, songId) ? QStringLiteral("Changes not on screen")
                                                         : QStringLiteral("Changes not saved");
}

QString HeldTyping::messageFor(const QString &songId) const
{
    if (!holds(songId))
        return {};
    if (find(songId)->stored == Stored::Changed)
        return QStringLiteral("The song's lyrics changed since you typed. Apply replaces them with yours.");
    return LiveDocument::editsReachLive(*m_live, songId) ? QStringLiteral("The audience doesn't see your changes yet.")
                                                         : QStringLiteral("Your changes aren't saved yet.");
}

QString HeldTyping::deletedMessage() const
{
    const Entry *e = firstDeleted();
    return e ? QStringLiteral("\"%1\" was deleted with typing in Reflow that wasn't applied.").arg(e->typing.title)
             : QString();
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

bool HeldTyping::apply(const QString &songId)
{
    emit settleWanted();
    return holds(songId) && save(songId, /*replaceNewer=*/true, Library::Transaction::Lock::NowOrBusy);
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

// `replaceNewer` means that the operator chose Apply. If they were told that the lyrics changed, replace them.
bool HeldTyping::save(const QString &songId, bool replaceNewer, Library::Transaction::Lock lock)
{
    const QString folder = m_songs->folder();
    Entry *e = find(songId, folder);
    const bool told = e && e->stored == Stored::Changed;   // before the refresh below, which can find the change
    const bool open = sessionHas(songId);
    if (open) {
        m_session->refreshFromLibrary();   // can come back through sessionReset
        e = find(songId, folder);
    }
    if (!e || !m_songs->library())
        return false;
    const std::optional<Song> stored = m_songs->loadSong(QUuid::fromString(songId));
    if (!stored) {
        e->stored = Stored::Deleted;
        entriesChanged();
        return false;
    }
    // The session can hold an edit that it hasn't saved yet because the library is busy.
    const QString now = open ? m_session->lyrics() : lyricsText(*stored);
    if (now != e->typing.base && !(replaceNewer && told)) {
        e->stored = Stored::Changed;
        entriesChanged();
        return false;
    }
    const HeldText typing = e->typing;
    if (open) {
        m_session->endTypingStep();
        m_session->applyLyrics(typing.text);
        m_session->endTypingStep();
        const bool saved = m_session->flush();
        if (saved)
            remove(songId, folder);
        else if ((e = find(songId, folder)))
            e->inSession = true;   // the session tries again, and shows why it isn't saved
        entriesChanged();
        emit sessionTook(typing.text);
        return saved;
    }
    LyricsEdit edit = applyLyricsText(*stored, typing.text, m_songs->groupLibrary()->groups());
    const SongStore::Result r = m_songs->saveSong(edit.song, lock);
    if (r.ok) {
        for (const QString &w : std::as_const(edit.warnings))
            qCWarning(lcHeldTyping).noquote() << QStringLiteral("\"%1\": %2").arg(edit.song.title, w);
        remove(songId, folder);
        return true;
    }
    if (r.busy) {
        m_retry.start();
    } else if ((e = find(songId, folder))) {
        e->waits = true;
        qCWarning(lcHeldTyping).noquote()
            << QStringLiteral("the held typing in \"%1\" was not saved: %2").arg(typing.title, r.error);
    }
    entriesChanged();
    return false;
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

// Compares each held song of the open library with the library's copy.
void HeldTyping::checkStored()
{
    if (m_session && find(m_session->songId()))
        m_session->refreshFromLibrary();   // so Reflow shows the lyrics that the audience sees
    QStringList done;
    for (Entry &e : m_entries) {
        if (e.inSession || e.typing.folder != m_songs->folder())
            continue;
        const std::optional<Song> song = m_songs->loadSong(QUuid::fromString(e.typing.songId));
        if (!song) {
            e.stored = Stored::Deleted;
            continue;
        }
        const QString now = lyricsText(*song);
        e.stored = now == e.typing.base ? Stored::Same : Stored::Changed;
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
        if (e.typing.folder == m_songs->folder() && LiveDocument::editsReachLive(*m_live, e.typing.songId))
            e.waits = false;   // once it's no longer live, it's saved
        else if (savesItself(e))
            due << e.typing.songId;
    }
    for (const QString &songId : std::as_const(due))
        save(songId, /*replaceNewer=*/false, lock);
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
        const bool triedToSave = e.inSession
            || (savesItself(e) && !LiveDocument::editsReachLive(*m_live, e.typing.songId));
        *(triedToSave ? busy : unapplied) << e.typing.title;
    }
}

QString HeldTyping::pathBeside(const QString &journalPath)
{
    return QFileInfo(journalPath).absoluteDir().filePath(QStringLiteral("held-typing.json"));
}

void HeldTyping::start(const QString &path)
{
    const HeldTypingFile found = readHeldTyping(path);
    if (!found.error.isEmpty()) {
        // Keeps a copy aside, because the next write replaces the file.
        const QString aside = path + QStringLiteral(".unreadable");
        QFile::remove(aside);
        const bool kept = QFile::copy(path, aside);
        qCWarning(lcHeldTyping).noquote() << QStringLiteral("held typing from the last run wasn't all read: %1%2")
                                                 .arg(found.error, kept ? QStringLiteral("; the file is kept as ") + aside : QString());
    }
    for (const HeldText &typing : found.songs) {
        if (!find(typing.songId, typing.folder))
            m_entries << Entry{.typing = typing, .waits = true};
    }
    m_path = path;
    m_written = found.songs;
    connect(qApp, &QCoreApplication::aboutToQuit, this, &HeldTyping::finish);
    entriesChanged();
    checkLater(true);
}

void HeldTyping::finish()
{
    emit settleWanted();
    disconnect(m_live, nullptr, this, nullptr);
    if (m_songs->library()) {
        const QSignalBlocker quiet(m_songs);
        QStringList due;
        for (const Entry &e : std::as_const(m_entries)) {
            if (savesItself(e))
                due << e.typing.songId;
        }
        // The outputs close too, so this can wait for another program, as SongEditor's last save does.
        for (const QString &songId : std::as_const(due))
            save(songId, /*replaceNewer=*/false, Library::Transaction::Lock::Wait);
    }
    m_check.stop();
    m_retry.stop();
    for (const Entry &e : std::as_const(m_entries)) {
        if (!e.inSession)   // the session saves it as it closes, or logs it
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
    if (songs == m_written)
        return;
    if (const QString error = writeHeldTyping(m_path, songs); !error.isEmpty() && !m_warnedWriteFailure) {
        // This only matters after a crash. The typing is still held.
        m_warnedWriteFailure = true;
        qCWarning(lcHeldTyping).noquote() << "can't write" << m_path << ":" << error;
    } else if (error.isEmpty()) {
        m_written = songs;
    }
}

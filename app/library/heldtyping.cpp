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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QTextDocument>

#include <algorithm>
#include <utility>

using namespace visualis;

Q_LOGGING_CATEGORY(lcHeldTyping, "visualis.songs.heldtyping")

namespace {

// Pauses this close together make one undo step, as in SongEditor.
constexpr int kTypingMergeMs = 5000;
constexpr qint64 kMaxFileBytes = 16 * 1024 * 1024;

} // namespace

HeldTyping::HeldTyping(LiveState *live, SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_live(live)
    , m_songs(songs)
    , m_history([](const QString &a, const QString &b) { return a == b; })
{
    m_pause.setSingleShot(true);
    m_pause.setInterval(kPauseMs);
    connect(&m_pause, &QTimer::timeout, this, &HeldTyping::settle);
    m_check.setSingleShot(true);
    m_check.setInterval(0);
    connect(&m_check, &QTimer::timeout, this, &HeldTyping::check);
    m_retry.setSingleShot(true);
    m_retry.setInterval(kRetryMs);
    connect(&m_retry, &QTimer::timeout, this, &HeldTyping::check);
    connect(live, &LiveState::changed, this, [this] { checkLater(false); });
    connect(songs, &SongLibrary::storedSongsChanged, this, [this] { checkLater(true); });
    connect(songs, &SongLibrary::libraryChanged, this, [this] { checkLater(true); });
}

HeldTyping *HeldTyping::create(QQmlEngine *qml, QJSEngine *)
{
    return new HeldTyping(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                          qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void HeldTyping::setSession(SongEditor *session)
{
    if (session == m_session)
        return;
    if (m_session)
        disconnect(m_session, nullptr, this, nullptr);
    m_session = session;
    if (session) {
        connect(session, &SongEditor::leavingDocument, this, &HeldTyping::settle);
        connect(session, &SongEditor::lyricsReset, this, &HeldTyping::followSession);
        connect(session, &SongEditor::historyChanged, this, &HeldTyping::historyChanged);
        connect(session, &SongEditor::heldEditSaved, this, [this] {
            if (const Entry *e = find(m_song); e && e->inSession)
                remove(m_song);
        });
        followSession();
    }
    emit sessionChanged();
}

HeldTyping::Entry *HeldTyping::find(const QString &songId)
{
    const auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](const Entry &e) { return e.songId == songId; });
    return it == m_entries.end() ? nullptr : &*it;
}

const HeldTyping::Entry *HeldTyping::find(const QString &songId) const
{
    return const_cast<HeldTyping *>(this)->find(songId);
}

const HeldTyping::Entry *HeldTyping::shown() const
{
    return sessionHas(m_song) && holds(m_song) ? find(m_song) : nullptr;
}

bool HeldTyping::holds(const QString &songId) const
{
    const Entry *e = find(songId);
    return e && !e->inSession && !e->deleted;
}

bool HeldTyping::sessionHas(const QString &songId) const
{
    return m_session && m_session->loaded() && m_session->songId() == songId;
}

bool HeldTyping::reachesLive(const QString &songId) const
{
    return m_live && LiveDocument::editsReachLive(*m_live, songId);
}

void HeldTyping::remove(const QString &songId)
{
    if (m_entries.removeIf([&](const Entry &e) { return e.songId == songId; }) > 0)
        entriesChanged();
}

// Short enough for the smallest window.
QString HeldTyping::summary() const
{
    const Entry *e = shown();
    if (!e)
        return {};
    return e->conflict               ? QStringLiteral("Song changed elsewhere")
         : reachesLive(e->songId) ? QStringLiteral("Changes not on screen")
                                  : QStringLiteral("Changes not saved");
}

QString HeldTyping::messageFor(const QString &songId) const
{
    if (!holds(songId))
        return {};
    const Entry *e = find(songId);
    if (e->conflict)
        return QStringLiteral("The song's lyrics changed since you typed. Apply replaces them with yours.");
    return reachesLive(songId) ? QStringLiteral("The audience doesn't see your changes yet.")
                                  : QStringLiteral("Your changes aren't saved yet.");
}

QString HeldTyping::deletedMessage() const
{
    const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [](const Entry &e) { return e.deleted; });
    if (it == m_entries.cend())
        return {};
    return QStringLiteral("\"%1\" was deleted with typing in Reflow that wasn't applied.").arg(it->title);
}

void HeldTyping::copyDeleted() const
{
    const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [](const Entry &e) { return e.deleted; });
    if (it != m_entries.cend())
        QGuiApplication::clipboard()->setText(it->text);
}

void HeldTyping::dismissDeleted()
{
    const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [](const Entry &e) { return e.deleted; });
    if (it != m_entries.cend())
        remove(QString(it->songId));
}

QString HeldTyping::text() const
{
    if (const Entry *e = shown())
        return e->text;
    return m_session ? m_session->lyrics() : QString();
}

// Another song, or other lyrics in this one than what the field was typed into.
void HeldTyping::followSession()
{
    m_pause.stop();
    // Typing that hasn't paused yet belongs to the song as it was. leavingDocument usually settles it
    // first, but an edit from elsewhere and a delete don't send that.
    if (const std::optional<QString> typed = std::exchange(m_pending, std::nullopt);
        typed && *typed != m_clean && *typed != m_lyrics) {
        if (Entry *e = find(m_song))
            e->text = *typed;
        else
            m_entries << Entry{.songId = m_song, .title = m_title, .folder = m_songs ? m_songs->folder() : QString(),
                               .text = *typed, .base = m_lyrics};
    }
    m_song = m_session->songId();
    m_title = m_session->title();
    m_lyrics = m_clean = m_session->lyrics();
    // An undo dropped an edit that the session couldn't save.
    m_entries.removeIf([this](const Entry &e) { return e.inSession && e.songId == m_song && e.base == m_lyrics; });
    for (Entry &e : m_entries) {
        if (e.inSession && e.songId != m_song) {   // the session left without saving it
            e.inSession = false;
            e.waits = true;
        }
    }
    m_history.reset(m_lyrics);
    if (Entry *e = find(m_song); e && !e->inSession) {
        e->conflict = e->base != m_lyrics;
        m_history.commit(e->text, 0, {});
    }
    checkLater(true);
    entriesChanged();
    emit historyChanged();
    emit textReset();
}

void HeldTyping::typed(const QString &text)
{
    if (!sessionHas(m_song))
        return;
    m_pending = text;
    m_pause.start();
}

void HeldTyping::settle()
{
    m_pause.stop();
    if (!m_pending)
        return;
    const QString text = *std::exchange(m_pending, std::nullopt);
    if (!sessionHas(m_song))
        return;
    m_history.commit(text, 0, QStringLiteral("typing"), kTypingMergeMs);
    take(text);
    emit historyChanged();
}

// Saves or holds `text` as the lyrics of the session's song.
void HeldTyping::take(const QString &text)
{
    if (const Entry *e = find(m_song); e && e->inSession)
        remove(m_song);   // the session has that text, and `text` follows it
    if (text == m_clean || text == m_lyrics) {
        remove(m_song);
        return;
    }
    Entry *e = find(m_song);
    if (!e && !reachesLive(m_song)) {
        m_session->applyLyrics(text);
        applied(text);
        return;
    }
    if (e) {
        e->text = text;
        e->waits = false;
    } else {
        m_entries << Entry{.songId = m_song, .title = m_session->title(), .folder = m_songs->folder(),
                           .text = text, .base = m_lyrics};
    }
    entriesChanged();
    checkLater(false);   // typing left from a crash or a refused save, in a song that isn't live
}

void HeldTyping::applied(const QString &text)
{
    m_clean = text;
    m_lyrics = m_session->lyrics();
    m_history.reset(text);
    emit historyChanged();
}

void HeldTyping::endTypingStep()
{
    settle();
    m_history.breakMerge();
    if (m_session)
        m_session->endTypingStep();
}

bool HeldTyping::canUndo() const
{
    return m_history.canUndo() || (!held() && m_session && m_session->canUndo());
}

bool HeldTyping::canRedo() const
{
    return m_history.canRedo() || (!held() && m_session && m_session->canRedo());
}

void HeldTyping::undo()
{
    settle();
    if (m_history.canUndo())
        showStep(m_history.undo({text(), 0})->doc);
    else if (!held() && m_session)
        m_session->undo();
}

void HeldTyping::redo()
{
    settle();
    if (m_history.canRedo())
        showStep(m_history.redo({text(), 0})->doc);
    else if (!held() && m_session)
        m_session->redo();
}

void HeldTyping::showStep(const QString &text)
{
    take(text);
    emit historyChanged();
    emit textReset();
}

bool HeldTyping::apply(const QString &songId)
{
    settle();
    return holds(songId) && save(songId, /*replaceNewer=*/true, Library::Transaction::Lock::NowOrBusy);
}

void HeldTyping::discard(const QString &songId)
{
    settle();
    if (!holds(songId))
        return;
    const bool open = sessionHas(songId);
    remove(songId);
    if (!open)
        return;
    m_history.commit(m_lyrics, 0, {});
    emit historyChanged();
    emit textReset();
}

void HeldTyping::clearFieldUndo(QQuickTextDocument *document) const
{
    if (document && document->textDocument())
        document->textDocument()->clearUndoRedoStacks();
}

// `replaceNewer`: the operator chose Apply, so if they were told that the lyrics changed, replace them.
bool HeldTyping::save(const QString &songId, bool replaceNewer, Library::Transaction::Lock lock)
{
    const Entry *before = find(songId);
    const bool told = before && before->conflict;   // before the refresh below, which can find the change
    const bool open = sessionHas(songId);
    if (open)
        m_session->refreshFromLibrary();   // can come back through followSession
    const std::optional<Song> stored = m_songs ? m_songs->loadSong(QUuid::fromString(songId)) : std::nullopt;
    Entry *e = find(songId);
    if (!e || !stored || (open && !sessionHas(songId))) {
        checkLater(true);
        return false;
    }
    // The session can hold an edit that a busy library doesn't have yet.
    const QString now = open ? m_session->lyrics() : lyricsText(*stored);
    if (now != e->base && !(replaceNewer && told)) {
        e->conflict = true;
        entriesChanged();
        return false;
    }
    const QString text = e->text;
    if (open) {
        m_session->endTypingStep();
        m_session->applyLyrics(text);
        m_session->endTypingStep();
        const bool saved = m_session->flush();
        applied(text);
        if (saved)
            remove(songId);
        else if ((e = find(songId)))
            e->inSession = true;   // the session tries again, and shows why it isn't saved
        entriesChanged();
        return true;
    }
    LyricsEdit edit = applyLyricsText(*stored, text, m_songs->groupLibrary()->groups());
    const SongStore::Result r = m_songs->saveSong(edit.song, lock);
    if (r.ok) {
        for (const QString &w : std::as_const(edit.warnings))
            qCWarning(lcHeldTyping).noquote() << QStringLiteral("\"%1\": %2").arg(edit.song.title, w);
        remove(songId);
        return true;
    }
    if (r.busy) {
        m_retry.start();
    } else if ((e = find(songId))) {
        e->waits = true;
        qCWarning(lcHeldTyping).noquote()
            << QStringLiteral("the held typing in \"%1\" was not saved: %2").arg(e->title, r.error);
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
    if (!m_songs || !m_songs->library())
        return;   // libraryChanged checks again
    if (std::exchange(m_checkStored, false))
        checkStored();
    saveDue(Library::Transaction::Lock::NowOrBusy);
}

// Compares each held song with the library's copy.
void HeldTyping::checkStored()
{
    if (find(m_song) && sessionHas(m_song))
        m_session->refreshFromLibrary();   // so Reflow shows the lyrics that the audience sees
    QStringList done;
    for (Entry &e : m_entries) {
        if (e.inSession)
            continue;
        const std::optional<Song> stored = m_songs->loadSong(QUuid::fromString(e.songId));
        // In another library, the song can still be in its own.
        e.deleted = !stored && e.folder == m_songs->folder();
        if (!stored)
            continue;
        const QString now = lyricsText(*stored);
        e.conflict = now != e.base;
        if (e.conflict && lyricsText(applyLyricsText(*stored, e.text, m_songs->groupLibrary()->groups()).song) == now)
            done << e.songId;   // the song has the typing already
    }
    m_entries.removeIf([&](const Entry &e) { return done.contains(e.songId); });
    entriesChanged();
    if (done.contains(m_song) && sessionHas(m_song)) {
        applied(m_session->lyrics());
        emit textReset();
    }
}

void HeldTyping::saveDue(Library::Transaction::Lock lock)
{
    QStringList due;
    for (Entry &e : m_entries) {
        if (reachesLive(e.songId))
            e.waits = false;   // once it's no longer live, it's saved
        else if (!e.waits && !e.conflict && !e.deleted && !e.inSession)
            due << e.songId;
    }
    for (const QString &songId : std::as_const(due))
        save(songId, /*replaceNewer=*/false, lock);
    emit changed();   // `message` says whether the song is live
}

QString HeldTyping::pathBeside(const QString &journalPath)
{
    return QFileInfo(journalPath).absoluteDir().filePath(QStringLiteral("held-typing.json"));
}

void HeldTyping::start(const QString &path)
{
    m_path = path;
    readFile();
    connect(qApp, &QCoreApplication::aboutToQuit, this, &HeldTyping::finish);
    if (m_session)
        followSession();
    checkLater(true);
}

void HeldTyping::finish()
{
    settle();
    m_pause.stop();
    m_check.stop();
    m_retry.stop();
    if (m_live)
        disconnect(m_live, nullptr, this, nullptr);
    if (!m_songs || !m_songs->library())
        return;
    const QSignalBlocker quiet(m_songs);
    QStringList due;
    for (const Entry &e : std::as_const(m_entries)) {
        if (!e.waits && !e.conflict && !e.deleted && !e.inSession)
            due << e.songId;
    }
    for (const QString &songId : std::as_const(due)) {
        // The outputs close too, so this can wait for another program, as SongEditor's last save does.
        if (!save(songId, /*replaceNewer=*/false, Library::Transaction::Lock::Wait))
            qCWarning(lcHeldTyping).noquote()
                << "typing held in Reflow wasn't saved at quit; it's kept for the next start";
    }
    m_check.stop();
    m_retry.stop();
}

void HeldTyping::readFile()
{
    QFile file(m_path);
    if (!file.exists())
        return;
    QString error;
    QJsonParseError parsed;
    QJsonDocument doc;
    if (!file.open(QIODevice::ReadOnly))
        error = file.errorString();
    else if (file.size() > kMaxFileBytes)
        error = QStringLiteral("too large");
    else if (doc = QJsonDocument::fromJson(file.readAll(), &parsed); !doc.isObject())
        error = parsed.error == QJsonParseError::NoError ? QStringLiteral("not an object") : parsed.errorString();
    file.close();
    qsizetype skipped = 0;
    const QJsonArray songs = doc.object().value(QStringLiteral("songs")).toArray();
    for (const QJsonValue &v : songs) {
        const QJsonObject o = v.toObject();
        Entry e{.songId = o.value(QStringLiteral("song")).toString(), .title = o.value(QStringLiteral("title")).toString(),
                .folder = o.value(QStringLiteral("library")).toString(), .text = o.value(QStringLiteral("text")).toString(),
                .base = o.value(QStringLiteral("base")).toString(), .waits = true};
        if (QUuid::fromString(e.songId).isNull() || !o.value(QStringLiteral("text")).isString()
            || !o.value(QStringLiteral("base")).isString())
            ++skipped;
        else if (!find(e.songId))
            m_entries << e;
    }
    if (skipped > 0)
        error = QStringLiteral("%1 of its songs can't be read").arg(skipped);
    if (error.isEmpty())
        return;
    // Kept aside, because the next write replaces the file.
    const QString aside = m_path + QStringLiteral(".unreadable");
    QFile::remove(aside);
    const bool kept = QFile::copy(m_path, aside);
    qCWarning(lcHeldTyping).noquote() << QStringLiteral("held typing from the last run wasn't all read: %1%2")
                                             .arg(error, kept ? QStringLiteral("; the file is kept as ") + aside : QString());
}

void HeldTyping::entriesChanged()
{
    emit changed();
    if (m_path.isEmpty())
        return;
    QJsonArray songs;
    for (const Entry &e : std::as_const(m_entries)) {
        songs << QJsonObject{{"song", e.songId}, {"title", e.title}, {"library", e.folder}, {"text", e.text}, {"base", e.base}};
    }
    if (songs.isEmpty()) {
        if (QFile::exists(m_path) && !QFile::remove(m_path))
            qCWarning(lcHeldTyping).noquote() << "can't remove" << m_path;
        m_written.clear();
        return;
    }
    const QByteArray json = QJsonDocument(QJsonObject{{"version", 1}, {"songs", songs}}).toJson();
    if (json == m_written)
        return;
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path);
    if (file.open(QIODevice::WriteOnly) && file.write(json) == json.size() && file.commit()) {
        m_written = json;
    } else if (!m_warnedWriteFailure) {
        // It only matters after a crash. The typing is still held.
        m_warnedWriteFailure = true;
        qCWarning(lcHeldTyping).noquote() << "can't write" << m_path << ":" << file.errorString();
    }
}

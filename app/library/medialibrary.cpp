#include "library/medialibrary.h"
#include "library/backup.h"
#include "library/songlibrary.h"
#include "library/library.h"
#include "media/mediafiles.h"
#include "media/medialimits.h"
#include "media/mediaprobe.h"
#include "media/mediaresolve.h"
#include "media/mediastore.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMutex>
#include <QQmlEngine>
#include <QThread>

#include <atomic>

Q_LOGGING_CATEGORY(lcMedia, "visualis.media")

using namespace visualis;
using namespace std::chrono_literals;

// One file the worker has finished with. Its copy and thumbnail are still in .partial/: only
// the GUI thread publishes them, and only it deletes published files.
struct MediaImportFile {
    QString name;
    std::optional<MediaAsset> asset;   // probed: everything but id and file
    QString extension;
    QString partial;                   // the copy
    QString thumbnailPartial;          // empty if none
    QString skipped;
    QString error;
    QStringList warnings;
    QDeadlineTimer lockDeadline = QDeadlineTimer(QDeadlineTimer::Forever);   // set once the library is busy
    bool waitedForLock = false;
    bool createdFile = false;   // publishing put the file there, rather than finding it there
};

namespace {

// A partial copy older than this was left by a crash; anything younger may be another
// Visualis copying into the same library (#97 review).
constexpr auto kStalePartial = 1h;

void removePartials(const MediaImportFile &f)
{
    if (!f.partial.isEmpty())
        QFile::remove(f.partial);
    if (!f.thumbnailPartial.isEmpty())
        QFile::remove(f.thumbnailPartial);
}

// For a file whose row will never be saved: its partials, and the file and thumbnail this
// import published if it was the one to put them there (#114). No row uses those. The
// hash wasn't in the library when the file was published, and only this thread saves rows.
void removeUnsaved(const MediaImportFile &f, const QString &mediaFolder)
{
    removePartials(f);
    if (!f.createdFile || !f.asset)
        return;
    for (const QString &relative : {f.asset->file, thumbnailFile(f.asset->contentHash)}) {
        if (const QString path = containedPath(mediaFolder, relative); !path.isEmpty())
            QFile::remove(path);
    }
}

// The worker's files: those given, and the images and videos directly inside given folders.
QStringList expand(const QStringList &paths)
{
    QStringList out;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.isDir()) {
            out << path;
            continue;
        }
        for (const QFileInfo &f : QDir(path).entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            if (mediaKindFor(f.fileName()))
                out << f.absoluteFilePath();
        }
    }
    return out;
}

// On the worker: copy, probe, and thumbnail, all inside .partial/.
MediaImportFile readOne(const QString &path, const QString &mediaFolder, const std::atomic_bool &stop, bool *cancelled)
{
    MediaImportFile out;
    out.name = QFileInfo(path).fileName();
    const std::optional<MediaAsset::Kind> kind = mediaKindFor(out.name);
    if (!kind) {
        out.skipped = QStringLiteral("not an image or video Visualis can show");
        return out;
    }
    const PartialCopy copy = copyToPartial(path, mediaFolder, medialimits::bytesFor(*kind), &stop);
    if (copy.cancelled) {
        *cancelled = true;
        return out;
    }
    if (!copy.ok()) {
        out.error = copy.error;
        return out;
    }
    MediaProbe probe = probeMedia(copy.path, *kind);
    if (!probe.ok()) {
        QFile::remove(copy.path);
        out.skipped = probe.error;
        return out;
    }
    out.partial = copy.path;
    out.extension = copy.extension;
    if (!probe.thumbnail.isNull()) {
        out.thumbnailPartial = saveThumbnailPartial(probe.thumbnail, mediaFolder);
        if (out.thumbnailPartial.isEmpty())
            probe.warnings << QStringLiteral("no thumbnail could be saved");
    }
    out.warnings = probe.warnings;
    out.asset = MediaAsset{{}, copy.hash, {}, out.name, *kind, probe.width, probe.height,
                           probe.durationMs, probe.frameRate, probe.codec, {}};
    return out;
}

// Restores a row whose file went missing or was truncated (#113, #421). Puts the content copy
// in `existing` in place as the file, and the thumbnail copy, if there is one, as the
// thumbnail. Each copy is either used or removed.
Publish putBack(const QString &mediaFolder, const MediaAsset &existing, const QString &partial,
                const QString &thumbnailPartial)
{
    const Publish published = publishPartial(partial, mediaFolder, existing.file);
    if (thumbnailPartial.isEmpty())
        return published;
    if (published.ok())
        publishPartial(thumbnailPartial, mediaFolder, thumbnailFile(existing.contentHash));
    else
        QFile::remove(thumbnailPartial);
    return published;
}

QString details(const MediaAsset &a)
{
    QStringList parts;
    if (a.width > 0 && a.height > 0)
        parts << QStringLiteral("%1 × %2").arg(a.width).arg(a.height);
    if (a.kind == MediaAsset::Kind::Video) {
        if (a.durationMs > 0)
            parts << durationText(a.durationMs);
        if (a.frameRate > 0)
            parts << QStringLiteral("%1 fps").arg(QString::number(a.frameRate, 'g', 4));
        if (!a.codec.isEmpty())
            parts << a.codec;
        if (a.atEnd == MediaAsset::AtEnd::Next)
            parts << QStringLiteral("then next");
    } else if (a.stillMs > 0) {
        parts << QStringLiteral("stays ") + durationText(a.stillMs);
    }
    return parts.join(QStringLiteral(" · "));
}

// Returns the reason a library write failed, in words for the operator.
QString whyNotSaved(const MediaStore::Result &r)
{
    return r.busy ? QStringLiteral("another program is using the library. Try again.") : r.error;
}

// Why an import brought in no file, for ImportOutcome::why.
QString whyNoneImported(const SongLibrary::ImportSummary &summary)
{
    for (const auto &list : {summary.failed, summary.skipped}) {
        if (!list.isEmpty())
            return list.first().second;
    }
    if (summary.stopped)
        return QStringLiteral("the import was stopped");
    return summary.warnings.isEmpty() ? QStringLiteral("no file was found") : summary.warnings.first();
}

} // namespace

struct MediaLibrary::ImportState {
    std::atomic_bool stop = false;
    std::atomic_int done = 0;
    std::atomic_int total = -1;   // until the folders are listed
    QMutex mutex;
    QList<MediaImportFile> finished;   // guarded by mutex
    bool abandoned = false;            // guarded by mutex; nothing will take what it finishes
};

struct MediaLibrary::ImportRun {
    QThread *thread = nullptr;
    bool threadDone = false;
    std::shared_ptr<ImportState> state;
    QString mediaFolder;
    bool discard = false;          // the library it was copying into has been closed
    QList<MediaImportFile> pending;   // finished by the worker, not yet saved, in order
    bool waitingForLock = false;
    SongLibrary::ImportSummary summary;
    QList<QUuid> assets;      // of the files now in the library, for `ended`
    ImportEnded ended;

    // Records a file that is in the library as `asset`, whether it was just added or already there.
    void fileImported(const MediaImportFile &file, const QUuid &asset)
    {
        summary.imported << file.name;
        assets << asset;
    }
    void alreadyThere(const MediaImportFile &file, const MediaAsset &existing)
    {
        summary.skipped << std::pair{file.name, QStringLiteral("already in the library as \"%1\"").arg(existing.originalName)};
        assets << existing.id;
    }
};

MediaLibrary::MediaLibrary(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    m_importPoll.setInterval(100);
    connect(&m_importPoll, &QTimer::timeout, this, &MediaLibrary::saveFinishedFiles);
    if (m_songs) {
        connect(m_songs, &SongLibrary::libraryChanged, this, &MediaLibrary::libraryChanged);
        connect(m_songs, &SongLibrary::itemsImported, this, &MediaLibrary::reloadAssets);
    }
    libraryChanged();
}

MediaLibrary::~MediaLibrary()
{
    if (!m_import)
        return;
    // As SongLibrary: stop, give the file in hand a moment, and leave the worker to the
    // process exit if it's still busy. It holds nothing of this object's. Unsaved copies stay
    // in .partial/ and are swept once stale; files published but still waiting for their row
    // are removed now (#114).
    for (const MediaImportFile &f : std::as_const(m_import->pending))
        removeUnsaved(f, m_import->mediaFolder);
    m_import->state->stop = true;
    if (!m_import->thread)   // already left behind (#115)
        return;
    disconnect(m_import->thread, nullptr, this, nullptr);
    if (m_import->thread->wait(3000))
        delete m_import->thread;
    else
        qCWarning(lcMedia) << "media import still running at quit";
}

MediaLibrary *MediaLibrary::create(QQmlEngine *qml, QJSEngine *)
{
    return new MediaLibrary(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void MediaLibrary::libraryChanged()
{
    if (m_import) {
        // Stop without waiting. Nothing more is published: what's left is removed as it
        // arrives, along with any file published but still waiting for its row (#97
        // review, #114).
        m_import->state->stop = true;
        m_import->discard = true;
        abandonIfStuck();
        emit importProgressChanged();
    }
    m_store.reset();
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (library) {
        removeStalePartialCopies(library->mediaPath(), kStalePartial);
        // What a restore left behind when a quit stopped it (#351).
        visualis::discardRestore(library->folder());
        m_store = std::make_unique<MediaStore>(*library);
        // A crash between publishing and saving leaves a file no row uses (#114). Swept only
        // when every hash could be read, since a missing one would cost a file in use.
        if (const std::optional<QSet<QString>> inUse = m_store->contentHashes())
            removeUnusedMediaFiles(library->mediaPath(), *inUse);
    }
    reloadAssets();
    if (m_import)
        saveFinishedFiles();
}

bool MediaLibrary::canImport(const QUrl &file) const
{
    return file.isLocalFile() && mediaKindFor(file.fileName()).has_value();
}

bool MediaLibrary::importFiles(const QList<QUrl> &urls, ImportEnded ended)
{
    if (!m_store || !m_songs || !m_songs->library() || m_import)
        return false;
    QStringList paths;
    for (const QUrl &url : urls) {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    if (paths.isEmpty())
        return false;

    auto state = std::make_shared<ImportState>();
    const QString mediaFolder = m_songs->library()->mediaPath();
    QThread *thread = QThread::create([state, paths, mediaFolder, pause = m_workerPause] {
        const QStringList files = expand(paths);
        state->total = int(files.size());
        for (const QString &path : files) {
            if (state->stop)
                break;
            bool cancelled = false;
            MediaImportFile f = readOne(path, mediaFolder, state->stop, &cancelled);
            if (cancelled)
                break;
            if (pause)
                pause();
            {
                QMutexLocker lock(&state->mutex);
                if (state->abandoned) {   // the import finished without this worker (#115)
                    removePartials(f);
                    break;
                }
                state->finished << std::move(f);
            }
            ++state->done;
        }
    });
    ++m_importGeneration;
    m_import = std::make_unique<ImportRun>();
    m_import->thread = thread;
    m_import->state = state;
    m_import->mediaFolder = mediaFolder;
    m_import->ended = std::move(ended);
    connect(thread, &QThread::finished, this, [this] {
        m_import->threadDone = true;
        saveFinishedFiles();
    });
    thread->start();
    m_importPoll.start();
    emit importingChanged();
    emit importProgressChanged();
    return true;
}

void MediaLibrary::stopImport()
{
    if (!m_import)
        return;
    m_import->state->stop = true;
    abandonIfStuck();
    emit importProgressChanged();
}

void MediaLibrary::abandonIfStuck()
{
    QTimer::singleShot(m_abandonAfterMs, this, [this, generation = m_importGeneration] {
        if (m_import && m_importGeneration == generation && !m_import->threadDone)
            abandonWorker();
    });
}

void MediaLibrary::abandonWorker()
{
    // The worker is stuck in a read that won't return (#115). Finish without it, so the
    // operator can import again. If the read ever returns, the worker sees `abandoned`,
    // removes its copy, and stops; the thread then deletes itself.
    {
        QMutexLocker lock(&m_import->state->mutex);
        m_import->state->abandoned = true;
    }
    QThread *thread = std::exchange(m_import->thread, nullptr);
    disconnect(thread, nullptr, this, nullptr);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    if (thread->isFinished())   // it finished before the connection was made
        thread->deleteLater();  // safe to call twice
    qCWarning(lcMedia) << "media import worker didn't stop; left behind";
    m_import->threadDone = true;
    m_import->summary.warnings << QStringLiteral("A file being read didn't respond, so the import stopped without it.");
    saveFinishedFiles();
}

void MediaLibrary::setLockWaitLimit(int ms)
{
    m_lockWaitLimitMs = ms;
}

void MediaLibrary::setAbandonAfter(int ms)
{
    m_abandonAfterMs = ms;
}

void MediaLibrary::setWorkerPause(std::function<void()> pause)
{
    m_workerPause = std::move(pause);
}

bool MediaLibrary::saveOne(MediaImportFile &f)
{
    SongLibrary::ImportSummary &summary = m_import->summary;
    if (m_import->discard || !m_store) {
        removeUnsaved(f, m_import->mediaFolder);
        return true;
    }
    if (!f.skipped.isEmpty()) {
        summary.skipped << std::pair{f.name, f.skipped};
        return true;
    }
    if (!f.error.isEmpty() || !f.asset) {
        summary.failed << std::pair{f.name, f.error};
        return true;
    }
    // The same content is already an asset, under whatever extension: one file, one row.
    if (const std::optional<MediaAsset> existing = m_store->findByHash(f.asset->contentHash)) {
        const QFileInfo there(containedPath(m_import->mediaFolder, existing->file));
        if (there.isFile() && there.size() == QFileInfo(f.partial).size()) {
            removePartials(f);
            m_import->alreadyThere(f, *existing);
            return true;
        }
        // A crash or power loss left the row without its whole file (#113). This copy has the
        // same content, so it takes the file's place under the existing row.
        const Publish published = putBack(m_import->mediaFolder, *existing, std::exchange(f.partial, {}),
                                          std::exchange(f.thumbnailPartial, {}));
        if (!published.ok()) {
            summary.failed << std::pair{f.name, published.error};
            return true;
        }
        m_import->fileImported(f, existing->id);
        summary.warnings << QStringLiteral("%1: replaced the library's missing or damaged copy of \"%2\"")
                                .arg(f.name, existing->originalName);
        return true;
    }

    MediaAsset &asset = *f.asset;
    if (asset.file.isEmpty()) {
        asset.file = mediaFileFor(asset.contentHash, f.extension);
        const Publish published = publishPartial(f.partial, m_import->mediaFolder, asset.file);
        f.partial.clear();
        f.createdFile = published.ok() && !published.existed;
        if (!published.ok()) {
            removePartials(f);
            summary.failed << std::pair{f.name, published.error};
            return true;
        }
        if (!f.thumbnailPartial.isEmpty()) {
            if (const Publish thumb = publishPartial(f.thumbnailPartial, m_import->mediaFolder, thumbnailFile(asset.contentHash));
                !thumb.ok())
                f.warnings << QStringLiteral("no thumbnail: %1").arg(thumb.error);
            f.thumbnailPartial.clear();
        }
    }
    // The file must be there when its row is saved: a row with no file shows nothing on Sunday.
    const QString path = containedPath(m_import->mediaFolder, asset.file);
    if (path.isEmpty() || !QFileInfo(path).isFile()) {
        summary.failed << std::pair{f.name, QStringLiteral("its copy in the library went missing")};
        return true;
    }

    const MediaStore::Result r = m_store->save(asset);
    if (r.busy) {
        if (!f.waitedForLock) {
            f.waitedForLock = true;
            f.lockDeadline = QDeadlineTimer(m_lockWaitLimitMs);
        }
        if (!f.lockDeadline.hasExpired())
            return false;   // try again on the next poll; never wait here
    }
    if (!r.ok) {
        // Another Visualis saved the same content first (the hash is unique): a skip.
        if (const std::optional<MediaAsset> existing = m_store->findByHash(asset.contentHash)) {
            m_import->alreadyThere(f, *existing);
            return true;
        }
        // Unlink only a file this import put there and no row uses. One that was already
        // there may be another import's, about to be saved.
        if (f.createdFile && !m_store->isReferenced(asset.file)) {
            QFile::remove(path);
            if (const QString thumb = containedPath(m_import->mediaFolder, thumbnailFile(asset.contentHash)); !thumb.isEmpty())
                QFile::remove(thumb);
        }
        summary.failed << std::pair{f.name, r.busy ? QStringLiteral("another program kept the library busy; import it again")
                                                   : r.error};
        return true;
    }
    m_import->fileImported(f, asset.id);
    for (const QString &w : std::as_const(f.warnings))
        summary.warnings << QStringLiteral("%1: %2").arg(f.name, w);
    return true;
}

void MediaLibrary::saveFinishedFiles()
{
    if (!m_import)
        return;
    {
        QMutexLocker lock(&m_import->state->mutex);
        m_import->pending << std::exchange(m_import->state->finished, {});
    }
    const qsizetype before = m_import->summary.imported.size();
    bool waiting = false;
    while (!m_import->pending.isEmpty()) {
        if (!saveOne(m_import->pending.first())) {
            waiting = true;   // in order: the rest wait behind it
            break;
        }
        m_import->pending.removeFirst();
    }
    if (m_import->summary.imported.size() != before)
        reloadAssets();
    m_import->waitingForLock = waiting;
    emit importProgressChanged();
    if (m_import->threadDone && m_import->pending.isEmpty())
        finishImport();
}

void MediaLibrary::finishImport()
{
    m_importPoll.stop();
    std::unique_ptr<ImportRun> run = std::move(m_import);
    if (run->thread) {   // null if it was left behind
        run->thread->wait();   // already finished: returns at once
        delete run->thread;
    }
    if (run->discard) {
        if (run->ended)
            run->ended({{}, QStringLiteral("another library was opened")});
    } else {
        SongLibrary::ImportSummary &summary = run->summary;
        summary.filesDone = run->state->done;
        summary.filesTotal = run->state->total;   // -1 if stopped before the files were counted
        summary.stopped = run->state->stop && (summary.filesTotal < 0 || summary.filesDone < summary.filesTotal);
        if (run->ended)
            summary.addedTo = run->ended({run->assets, run->assets.isEmpty() ? whyNoneImported(summary) : QString()});
        summary.noun = summary.imported.size() == 1 ? QStringLiteral("file") : QStringLiteral("files");
        setReport(SongLibrary::importReport(summary));
    }
    emit importingChanged();
    emit importProgressChanged();
    emit importFinished();
}

QVariant MediaLibrary::usedBy(const QString &id) const
{
    if (!m_store)
        return {};
    const std::optional<MediaStore::UsedBy> used = m_store->usedBy(QUuid::fromString(id));
    if (!used)
        return {};
    QStringList out = used->services;
    for (const QString &song : used->songs)
        out << tr("the song \u201c%1\u201d").arg(song);
    for (const QString &tmpl : used->templates)
        out << tr("the template \u201c%1\u201d").arg(tmpl);
    for (const QString &prop : used->props)
        out << tr("the prop \u201c%1\u201d").arg(prop);
    for (const QString &macro : used->macros)
        out << tr("the macro \u201c%1\u201d").arg(macro);
    if (used->churchLogo)
        out << tr("the church logo");
    return out;
}

bool MediaLibrary::removeAsset(const QString &id)
{
    if (!m_store)
        return false;
    // Deleting the file the outputs are playing would freeze them at the next loop or restart.
    QString why;
    for (const auto &inUse : m_inUse) {
        if (why.isEmpty())
            why = inUse(QUuid::fromString(id));
    }
    if (!why.isEmpty()) {
        const std::optional<MediaAsset> asset = m_store->load(QUuid::fromString(id));
        setReport(QStringLiteral("Couldn't delete \"%1\": %2").arg(asset ? asset->originalName : QStringLiteral("it"), why));
        return false;
    }
    // On the GUI thread, like every import's publish and save, so a delete can't interleave
    // with them: a pending import of the same content publishes its own copy afterwards.
    if (const MediaStore::Result r = m_store->remove(QUuid::fromString(id)); !r.ok) {
        setReport(r.busy ? QStringLiteral("Couldn't delete it: %1").arg(whyNotSaved(r)) : r.error);
        return false;
    }
    reloadAssets();
    return true;
}

bool MediaLibrary::finishChange(const QUuid &id, const MediaStore::Result &result, const QString &failure)
{
    if (!result.ok) {
        const std::optional<MediaAsset> found = m_store->load(id);
        setReport(failure.arg(found ? found->originalName : QStringLiteral("it")) + QStringLiteral(": ")
                  + whyNotSaved(result));
        return false;
    }
    reloadAssets();
    return true;
}

bool MediaLibrary::setAtEnd(const QString &id, const QString &atEnd)
{
    if (!m_store)
        return false;
    const std::optional<MediaAsset::AtEnd> choice = atEndFromName(atEnd);
    if (!choice) {
        setReport(QStringLiteral("Couldn't change what the video does at its end: \"%1\" isn't a choice.").arg(atEnd));
        return false;
    }
    const QUuid asset = QUuid::fromString(id);
    QString failure = QStringLiteral("Couldn't change \"%1\" to loop");
    if (*choice == MediaAsset::AtEnd::Hold)
        failure = QStringLiteral("Couldn't change \"%1\" to play once");
    else if (*choice == MediaAsset::AtEnd::Next)
        failure = QStringLiteral("Couldn't change \"%1\" to go on to the next file");
    if (!finishChange(asset, m_store->setAtEnd(asset, *choice), failure))
        return false;
    emit atEndChanged(asset, *choice);
    return true;
}

bool MediaLibrary::setScaling(const QString &id, const QString &scaling)
{
    if (!m_store)
        return false;
    const std::optional<MediaAsset::Scaling> choice = scalingFromName(scaling);
    if (!choice) {
        setReport(QStringLiteral("Couldn't change the scaling: \"%1\" isn't a choice.").arg(scaling));
        return false;
    }
    const QUuid asset = QUuid::fromString(id);
    if (!finishChange(asset, m_store->setScaling(asset, *choice),
                      QStringLiteral("Couldn't change the scaling of \"%1\" to ") + scaling))
        return false;
    emit scalingChanged(asset, *choice);
    return true;
}

bool MediaLibrary::setStillMs(const QStringList &ids, qint64 ms)
{
    if (!m_store || ids.isEmpty())
        return false;
    QList<QUuid> assets;
    for (const QString &id : ids)
        assets << QUuid::fromString(id);
    const MediaStore::Result result = m_store->setStillMs(assets, ms);
    if (assets.size() == 1)
        return finishChange(assets.first(), result, QStringLiteral("Couldn't change how long \"%1\" stays up"));
    if (!result.ok) {
        setReport(QStringLiteral("Couldn't change how long the stills stay up: ") + whyNotSaved(result));
        return false;
    }
    reloadAssets();
    return true;
}

QStringList MediaLibrary::restoreFiles(const QList<RestoreCopy> &copies)
{
    QStringList errors;
    bool restored = false;
    for (const RestoreCopy &c : copies) {
        // The asset was deleted after the search began, or it now belongs to another library.
        const auto asset = m_snapshot.assets.constFind(c.asset.id);
        if (!m_store || asset == m_snapshot.assets.cend() || asset->contentHash != c.asset.contentHash
            || asset->file.isEmpty()) {
            QFile::remove(c.partial);
            if (!c.thumbnailPartial.isEmpty())
                QFile::remove(c.thumbnailPartial);
            errors << QStringLiteral("it's no longer in the library");
            continue;
        }
        const Publish published = putBack(m_snapshot.folder, *asset, c.partial, c.thumbnailPartial);
        errors << published.error;
        restored = restored || published.ok();
    }
    if (restored) {
        // The rows are unchanged, but what they show changed. A row may now have a thumbnail,
        // and the preflight should now find its file.
        ++m_revision;
        emit assetsChanged();
        emit snapshotChanged();
    }
    return errors;
}

// The states of the library's own files. A deleted file's state would come back with the file when somebody
// imports it again, because its hash is the same.
static QHash<QString, MediaStatus> ofAssets(const QHash<QString, MediaStatus> &files, const MediaSnapshot &snapshot)
{
    QHash<QString, MediaStatus> out;
    if (files.isEmpty())
        return out;
    for (const MediaAsset &asset : snapshot.assets) {
        if (const auto file = files.constFind(asset.contentHash); file != files.constEnd())
            out.insert(file.key(), *file);
    }
    return out;
}

void MediaLibrary::reloadAssets()
{
    m_assets = m_store ? m_store->list() : QList<MediaAsset>{};
    Library *library = m_songs ? m_songs->library() : nullptr;
    const MediaSnapshot before = std::exchange(
        m_snapshot, snapshotOf(library && m_store ? library->mediaPath() : QString(), m_assets));
    if (m_snapshot.folder == before.folder)
        m_snapshot.inCloud = ofAssets(before.inCloud, m_snapshot);
    ++m_revision;
    emit assetsChanged();
    emit snapshotChanged();
    if (m_snapshot.inCloud != before.inCloud) {
        ++m_inCloudRevision;
        emit inCloudChanged();
    }
}

void MediaLibrary::setInCloud(const QHash<QString, MediaStatus> &found)
{
    const QHash<QString, MediaStatus> files = ofAssets(found, m_snapshot);
    if (files == m_snapshot.inCloud)
        return;
    m_snapshot.inCloud = files;
    ++m_inCloudRevision;
    emit inCloudChanged();
}

void MediaLibrary::noteInCloud(const QUuid &asset)
{
    const auto known = m_snapshot.assets.constFind(asset);
    if (known == m_snapshot.assets.constEnd() || m_snapshot.inCloud.contains(known->contentHash))
        return;
    QHash<QString, MediaStatus> files = m_snapshot.inCloud;
    files.insert(known->contentHash, MediaStatus::NotDownloaded);
    setInCloud(files);
}

QString MediaLibrary::inCloudText(const QString &id) const
{
    const QUuid asset = QUuid::fromString(id);
    return inCloudMessage(m_snapshot.downloadState(asset), {m_snapshot.assets.value(asset).originalName});
}

void MediaLibrary::setSearch(const QString &search)
{
    if (search == m_search)
        return;
    m_search = search;
    emit assetsChanged();
}

QVariantList MediaLibrary::assets() const
{
    QVariantList out;
    for (const MediaAsset &a : m_assets) {
        if (SongLibrary::matches(a.originalName, m_search))
            out << assetMap(a);
    }
    return out;
}

QVariantMap MediaLibrary::asset(const QString &id) const
{
    const QUuid wanted = QUuid::fromString(id);
    if (wanted.isNull())
        return {};
    for (const MediaAsset &a : m_assets) {
        if (a.id == wanted)
            return assetMap(a);
    }
    return {};
}

QVariantList MediaLibrary::assetsIn(const QStringList &ids, const QString &search) const
{
    QVariantList out;
    for (const QString &id : ids) {
        const auto asset = m_snapshot.assets.constFind(QUuid::fromString(id));
        if (asset != m_snapshot.assets.cend() && SongLibrary::matches(asset->originalName, search))
            out << assetMap(*asset);
    }
    return out;
}

QVariantMap MediaLibrary::assetMap(const MediaAsset &a) const
{
    const QString thumb = thumbnailPath(m_snapshot, a.id);
    return {
        {"id", a.id.toString(QUuid::WithoutBraces)},
        {"name", a.originalName},
        {"title", QFileInfo(a.originalName).completeBaseName()},
        {"kind", kindName(a.kind)},
        {"thumbnail", thumb.isEmpty() ? QUrl() : QUrl::fromLocalFile(thumb)},
        {"details", details(a)},
        {"atEnd", atEndName(a.atEnd)},
        {"scaling", scalingName(a.scaling)},
        {"stillMs", a.stillMs},
        {"stillLength", a.stillMs > 0 ? durationText(a.stillMs) : QString()},
    };
}

QString MediaLibrary::reportSummary() const
{
    return SongLibrary::summarizeReport(m_report, SongLibrary::kReportSummaryLines);
}

QString MediaLibrary::importProgress() const
{
    if (!m_import)
        return {};
    if (m_import->state->stop)
        return QStringLiteral("Stopping the import…");
    if (m_import->waitingForLock)
        return QStringLiteral("Waiting for the library: another program is using it…");
    const int total = m_import->state->total;
    if (total <= 0)
        return QStringLiteral("Importing…");
    return QStringLiteral("Importing %1 of %2 files…").arg(qMin(m_import->state->done + 1, total)).arg(total);
}

void MediaLibrary::setReport(const QString &report)
{
    m_report = report;
    if (!report.isEmpty())
        qCInfo(lcMedia).noquote() << report;
    emit reportChanged();
}

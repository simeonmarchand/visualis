#include "library/missingmediasearch.h"
#include "library/medialibrary.h"
#include "media/mediafiles.h"
#include "media/medialimits.h"
#include "media/mediaprobe.h"
#include "media/mediaresolve.h"
#include "media/mediasearch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QQmlEngine>
#include <QSettings>
#include <QThread>

#include <atomic>

using namespace visualis;

namespace {

const QString kFoldersKey = QStringLiteral("media/searchFolders");

} // namespace

// The worker's result for one missing asset. Its copies stay in media/.partial/ until the GUI
// thread publishes or removes them.
struct MissingMediaSearch::Found {
    MediaAsset asset;
    FoundCopy copy;             // copy.partial is empty when no file matched
    QString thumbnailPartial;   // empty unless the thumbnail was missing too
};

struct MissingMediaSearch::Run {
    struct State {
        std::atomic_bool stop = false;
        QMutex mutex;
        bool abandoned = false;   // guarded by mutex; nothing will take the results
        QList<Found> results;     // guarded by mutex
    };
    QThread *thread = nullptr;
    std::shared_ptr<State> state = std::make_shared<State>();
    QString mediaFolder;
    QStringList folders;                   // as they were when it started
    std::optional<QList<QUuid>> assets;    // nullopt: the whole library
};

MissingMediaSearch::MissingMediaSearch(MediaLibrary *media, QObject *parent)
    : QObject(parent)
    , m_media(media)
    , m_folders(QSettings().value(kFoldersKey).toStringList())
{
    connect(this, &MissingMediaSearch::foldersChanged, this, &MissingMediaSearch::canSearchChanged);
    connect(this, &MissingMediaSearch::searchingChanged, this, &MissingMediaSearch::canSearchChanged);
    if (m_media) {
        connect(m_media, &MediaLibrary::snapshotChanged, this, [this] {
            // Another library was opened, so anything the search copies would be discarded.
            if (m_run && m_media->snapshot().folder != m_run->mediaFolder)
                m_run->state->stop = true;
            emit canSearchChanged();
        });
    }
}

MissingMediaSearch::~MissingMediaSearch()
{
    if (!m_run)
        return;
    // The worker is left to finish on its own, because a folder on a network share can be slow
    // to respond.
    // Either the worker or this code removes the copies the worker made.
    m_run->state->stop = true;
    {
        QMutexLocker lock(&m_run->state->mutex);
        m_run->state->abandoned = true;
        removeCopies(std::exchange(m_run->state->results, {}));
    }
    disconnect(m_run->thread, nullptr, this, nullptr);
    connect(m_run->thread, &QThread::finished, m_run->thread, &QObject::deleteLater);
    if (m_run->thread->isFinished())
        m_run->thread->deleteLater();
}

MissingMediaSearch *MissingMediaSearch::create(QQmlEngine *qml, QJSEngine *)
{
    return new MissingMediaSearch(qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"));
}

bool MissingMediaSearch::addFolder(const QUrl &folder)
{
    const QString path = QDir::cleanPath(folder.toLocalFile());
    if (!folder.isLocalFile() || !QFileInfo(path).isDir() || m_folders.contains(path))
        return false;
    setFolders(m_folders + QStringList{path});
    return true;
}

bool MissingMediaSearch::removeFolder(const QString &folder)
{
    if (!m_folders.contains(folder))
        return false;
    QStringList folders = m_folders;
    folders.removeAll(folder);
    setFolders(folders);
    return true;
}

void MissingMediaSearch::setFolders(const QStringList &folders)
{
    m_folders = folders;
    m_unfound.clear();
    QSettings().setValue(kFoldersKey, m_folders);
    emit foldersChanged();
}

bool MissingMediaSearch::canSearch() const
{
    return !m_run && !m_folders.isEmpty() && m_media && !m_media->snapshot().folder.isEmpty();
}

bool MissingMediaSearch::searchLibrary()
{
    return start(std::nullopt);
}

void MissingMediaSearch::searchFor(const QList<QUuid> &assets)
{
    for (const QUuid &id : assets) {
        const bool inHand = m_run && (!m_run->assets || m_run->assets->contains(id));
        if (!id.isNull() && !inHand && !m_unfound.contains(id) && !m_queued.contains(id))
            m_queued << id;
    }
    if (!m_run)
        startQueued();
}

void MissingMediaSearch::startQueued()
{
    if (const QList<QUuid> assets = std::exchange(m_queued, {}); !assets.isEmpty())
        start(assets);
}

bool MissingMediaSearch::start(const std::optional<QList<QUuid>> &assets)
{
    if (!canSearch())
        return false;
    const MediaSnapshot snapshot = m_media->snapshot();
    m_run = std::make_unique<Run>();
    m_run->mediaFolder = snapshot.folder;
    m_run->folders = m_folders;
    m_run->assets = assets;
    m_run->thread = QThread::create([state = m_run->state, snapshot, assets, folders = m_folders] {
        QList<Found> found;
        QStringList names;
        for (const MediaAsset &asset : std::as_const(snapshot.assets)) {
            if ((!assets || assets->contains(asset.id)) && checkMedia(snapshot, asset.id).status == MediaStatus::Missing) {
                found << Found{asset, {}, {}};
                names << asset.originalName;
            }
        }
        const QHash<QString, QStringList> candidates = filesNamed(folders, names, &state->stop);
        for (Found &f : found) {
            f.copy = copyFirstMatching(candidates.value(fileNameKey(f.asset.originalName)), f.asset.contentHash,
                                       snapshot.folder, medialimits::bytesFor(f.asset.kind), &state->stop);
            if (f.copy.cancelled)
                break;
            if (!f.copy.ok() || QFileInfo::exists(thumbnailPath(snapshot.folder, f.asset.contentHash)))
                continue;
            if (const MediaProbe probe = probeMedia(f.copy.partial, f.asset.kind); !probe.thumbnail.isNull())
                f.thumbnailPartial = saveThumbnailPartial(probe.thumbnail, snapshot.folder);
        }
        QMutexLocker lock(&state->mutex);
        if (state->abandoned)
            removeCopies(found);
        else
            state->results = std::move(found);
    });
    connect(m_run->thread, &QThread::finished, this, &MissingMediaSearch::finish);
    // Runs at a lower priority than the outputs and the operator window, as the preflight does,
    // because it may run during a service.
    m_run->thread->start(QThread::LowPriority);
    emit searchingChanged();
    return true;
}

void MissingMediaSearch::finish()
{
    std::unique_ptr<Run> run = std::move(m_run);
    run->thread->wait();   // already finished: returns at once
    delete run->thread;
    QList<Found> found;
    {
        QMutexLocker lock(&run->state->mutex);
        found = std::exchange(run->state->results, {});
    }
    emit searchingChanged();
    // Another library was opened after the search started, which stopped the search. These
    // copies are in the old library's media folder.
    if (!m_media || m_media->snapshot().folder != run->mediaFolder || run->state->stop) {
        removeCopies(found);
        startQueued();
        return;
    }

    QList<MediaLibrary::RestoreCopy> copies;
    for (const Found &f : std::as_const(found)) {
        if (f.copy.ok())
            copies << MediaLibrary::RestoreCopy{f.asset, f.copy.partial, f.thumbnailPartial};
    }
    const QStringList errors = m_media->restoreFiles(copies);
    // If the search ran on a different folder list than the current one, a file it didn't find
    // may still be in the current folders.
    const bool sameFolders = run->folders == m_folders;
    QList<SearchOutcome> outcomes;
    qsizetype nextError = 0;   // errors are in the order of `copies`
    for (const Found &f : std::as_const(found)) {
        SearchOutcome o{f.asset.originalName, SearchOutcome::Result::NotFound, f.copy.source, {}, f.copy.skipped};
        if (f.copy.ok()) {
            o.error = errors.value(nextError++);
            o.result = o.error.isEmpty() ? SearchOutcome::Result::Restored : SearchOutcome::Result::Failed;
        } else if (sameFolders) {
            m_unfound.insert(f.asset.id);
        }
        outcomes << o;
    }
    // When the search follows the preflight, a file that reappeared on its own since then needs
    // no report line.
    if (found.isEmpty() && run->assets) {
        startQueued();
        return;
    }
    const SearchReport report = reportFor(outcomes);
    m_report = report.line;
    m_details = report.details;
    emit finished();
    startQueued();
}

void MissingMediaSearch::removeCopies(const QList<Found> &found)
{
    for (const Found &f : found) {
        if (!f.copy.partial.isEmpty())
            QFile::remove(f.copy.partial);
        if (!f.thumbnailPartial.isEmpty())
            QFile::remove(f.thumbnailPartial);
    }
}

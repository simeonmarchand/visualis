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

QString files(qsizetype n)
{
    return n == 1 ? QStringLiteral("1 missing file") : QStringLiteral("%1 missing files").arg(n);
}

} // namespace

// What the worker found for one missing asset. Its copies are in media/.partial/ until the GUI
// thread publishes or removes them.
struct MissingMediaSearch::Found {
    QUuid id;
    QString name;
    QString hash;
    QString partial;            // empty when no file matched
    QString thumbnailPartial;   // empty unless the thumbnail was missing too
    QString source;
    QStringList skipped;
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
    QList<QUuid> assets;   // empty: the whole library
};

MissingMediaSearch::MissingMediaSearch(MediaLibrary *media, QObject *parent)
    : QObject(parent)
    , m_media(media)
    , m_folders(QSettings().value(kFoldersKey).toStringList())
{
}

MissingMediaSearch::~MissingMediaSearch()
{
    if (!m_run)
        return;
    // Left to finish on its own: a folder on a network share can take a while to answer.
    // What it copies is removed, by it or here.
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

void MissingMediaSearch::setFolders(const QStringList &folders)
{
    m_folders = folders;
    m_unfound.clear();
    QSettings().setValue(kFoldersKey, m_folders);
    emit foldersChanged();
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

void MissingMediaSearch::searchFor(const QList<QUuid> &assets)
{
    for (const QUuid &id : assets) {
        const bool inHand = m_run && m_run->assets.contains(id);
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

bool MissingMediaSearch::searchLibrary()
{
    return start({});
}

bool MissingMediaSearch::start(const QList<QUuid> &assets)
{
    const MediaSnapshot snapshot = m_media ? m_media->snapshot() : MediaSnapshot{};
    if (m_run || m_folders.isEmpty() || snapshot.folder.isEmpty())
        return false;
    m_run = std::make_unique<Run>();
    m_run->mediaFolder = snapshot.folder;
    m_run->assets = assets;
    m_run->thread = QThread::create([state = m_run->state, snapshot, assets, folders = m_folders] {
        QList<Found> found;
        for (const MediaAsset &asset : std::as_const(snapshot.assets)) {
            if ((assets.isEmpty() || assets.contains(asset.id)) && checkMedia(snapshot, asset.id).status == MediaStatus::Missing)
                found << Found{asset.id, asset.originalName, asset.contentHash, {}, {}, {}, {}};
        }
        QStringList names;
        for (const Found &f : std::as_const(found))
            names << f.name;
        const QHash<QString, QStringList> candidates = filesNamed(folders, names, &state->stop);
        for (Found &f : found) {
            const MediaAsset &asset = snapshot.assets[f.id];
            const qint64 limit = asset.kind == MediaAsset::Kind::Video ? medialimits::kVideoBytes : medialimits::kImageBytes;
            const FoundCopy copy = copyFirstMatching(candidates.value(f.name), f.hash, snapshot.folder, limit, &state->stop);
            if (copy.cancelled)
                break;
            f.partial = copy.partial;
            f.source = copy.source;
            f.skipped = copy.skipped;
            if (!copy.ok() || QFileInfo::exists(thumbnailPath(snapshot.folder, f.hash)))
                continue;
            const MediaProbe probe = probeMedia(copy.partial, asset.kind);
            if (probe.thumbnail.isNull())
                continue;
            f.thumbnailPartial = newPartialPath(snapshot.folder, QStringLiteral(".jpg"));
            if (!probe.thumbnail.save(f.thumbnailPartial, "JPG", 85)) {
                QFile::remove(f.thumbnailPartial);
                f.thumbnailPartial.clear();
            }
        }
        QMutexLocker lock(&state->mutex);
        if (state->abandoned)
            removeCopies(found);
        else
            state->results = std::move(found);
    });
    connect(m_run->thread, &QThread::finished, this, &MissingMediaSearch::finish);
    m_run->thread->start();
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
    // Another library opened since: these copies are in the old one's media folder.
    if (!m_media || m_media->snapshot().folder != run->mediaFolder) {
        removeCopies(found);
        emit searchingChanged();
        startQueued();
        return;
    }

    qsizetype restored = 0;
    qsizetype notFound = 0;
    qsizetype failed = 0;
    QStringList details;
    for (const Found &f : std::as_const(found)) {
        if (f.partial.isEmpty()) {
            ++notFound;
            m_unfound.insert(f.id);
            details << QStringLiteral("%1: not found").arg(f.name);
        } else if (const QString error = m_media->restoreFile(f.id, f.hash, f.partial, f.thumbnailPartial); error.isEmpty()) {
            ++restored;
            details << QStringLiteral("%1: restored from %2").arg(f.name, f.source);
        } else {
            ++failed;
            details << QStringLiteral("%1: found at %2, but it couldn't be put back: %3").arg(f.name, f.source, error);
        }
        for (const QString &skipped : f.skipped)
            details << QStringLiteral("    %1").arg(skipped);
    }
    emit searchingChanged();
    // After the preflight, a file that came back on its own since needs no word.
    if (found.isEmpty() && !run->assets.isEmpty()) {
        startQueued();
        return;
    }
    QStringList parts;
    if (restored > 0)
        parts << QStringLiteral("Restored %1 from the search folders").arg(files(restored));
    if (notFound > 0)
        parts << QStringLiteral("%1 %2 in %3").arg(files(notFound), notFound == 1 ? "wasn't" : "weren't",
                                                   restored > 0 ? "them" : "the search folders");
    if (failed > 0)
        parts << QStringLiteral("%1 couldn't be put back").arg(files(failed));
    m_report = parts.isEmpty() ? QStringLiteral("No media is missing.") : parts.join(QStringLiteral("; ")) + '.';
    m_details = details.join('\n');
    emit finished();
    startQueued();
}

void MissingMediaSearch::removeCopies(const QList<Found> &found)
{
    for (const Found &f : found) {
        if (!f.partial.isEmpty())
            QFile::remove(f.partial);
        if (!f.thumbnailPartial.isEmpty())
            QFile::remove(f.thumbnailPartial);
    }
}

#include "library/mediapreflight.h"

#include "library/diskio.h"
#include "media/mediaprobe.h"

#include <QFutureWatcher>
#include <QPromise>
#include <QThread>

#include <utility>

using namespace visualis;

MediaPreflight::MediaPreflight(std::function<MediaSnapshot()> snapshot, QObject *parent)
    : QObject(parent)
    , m_snapshot(std::move(snapshot))
    , m_decode([](const QString &path, MediaAsset::Kind kind) { return probeMedia(path, kind).error; })
{
}

MediaPreflight::~MediaPreflight()
{
    stop();
}

void MediaPreflight::verify(const QList<QUuid> &assets)
{
    const QSet<QUuid> wanted(assets.cbegin(), assets.cend());
    m_checks.removeIf([&](const auto &entry) { return !wanted.contains(entry.key()); });
    start(assets);
}

void MediaPreflight::verifyNew(const QList<QUuid> &assets)
{
    QList<QUuid> run = m_waiting;
    for (const QUuid &id : assets) {
        if (!m_checks.contains(id) && !run.contains(id))
            run << id;
    }
    if (run == m_waiting)
        return;   // nothing new: the run in hand carries on
    start(run);
}

void MediaPreflight::forget()
{
    stop();
    m_checks.clear();
    m_turnedUp.clear();
    m_knownGood.clear();
    m_waiting.clear();
    emit changed();
}

void MediaPreflight::downloadsChanged()
{
    m_downloadsChanged = true;
    // Such a file may arrive before the current run ends, and then nothing shows that it was in iCloud.
    if (const MediaSnapshot snapshot = m_snapshot(); !snapshot.inCloud.isEmpty()) {
        for (const auto &[id, check] : std::as_const(m_checks).asKeyValueRange()) {
            if (check.status == MediaStatus::Missing && isInCloud(snapshot.downloadState(id)))
                m_turnedUp.insert(id);
        }
    }
    // The current run continues. If it restarted for each file that arrives, it might never finish a long video.
    if (!m_watcher && verifyOutdated())
        return;
    if (!m_taking)
        emit changed();
}

bool MediaPreflight::verifyOutdated()
{
    if (!std::exchange(m_downloadsChanged, false))
        return false;
    const MediaSnapshot snapshot = m_snapshot();
    const QSet<QUuid> turnedUp = std::exchange(m_turnedUp, {});
    QList<QUuid> outdated;
    for (const auto &[id, check] : std::as_const(m_checks).asKeyValueRange()) {
        const bool arrived = isInCloud(check.status) && !isInCloud(snapshot.downloadState(id));
        // iCloud may create a placeholder only after the check ran. The file isn't missing then.
        if (arrived || (check.status == MediaStatus::Missing && turnedUp.contains(id)))
            outdated << id;
    }
    if (outdated.isEmpty())
        return false;
    for (const QUuid &id : std::as_const(outdated))
        m_checks.remove(id);
    start(outdated);
    return true;
}

MediaChecks MediaPreflight::checks() const
{
    MediaChecks out = m_checks;
    if (const MediaSnapshot snapshot = m_snapshot(); !snapshot.inCloud.isEmpty()) {
        for (auto it = out.begin(); it != out.end(); ++it)
            *it = withDownloadState(*it, snapshot, it.key());
    }
    return out;
}

void MediaPreflight::start(const QList<QUuid> &assets)
{
    stop();
    m_waiting = assets;
    if (assets.isEmpty()) {
        emit changed();
        return;
    }
    m_stop = std::make_shared<std::atomic_bool>(false);
    auto promise = std::make_shared<QPromise<Verified>>();
    m_watcher = new QFutureWatcher<Verified>(this);
    QFutureWatcher<Verified> *watcher = m_watcher;
    connect(watcher, &QFutureWatcherBase::resultReadyAt, this, [this, watcher](int i) { take(watcher->resultAt(i)); });
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (m_watcher != watcher)
            return;
        m_watcher = nullptr;
        m_waiting.clear();
        if (verifyOutdated())
            return;
        emit changed();
    });
    watcher->setFuture(promise->future());

    QHash<QUuid, KnownGood> known;
    for (const QUuid &id : assets) {
        if (const auto k = m_knownGood.constFind(id); k != m_knownGood.constEnd())
            known.insert(id, *k);
    }
    QThread *thread = QThread::create([promise, snapshot = m_snapshot(), assets, decode = m_decode, known,
                                       needsDownload = m_needsDownload, stop = m_stop] {
        throttleThreadDiskIo();
        promise->start();
        for (const QUuid &id : assets) {
            if (*stop)
                break;
            const auto k = known.constFind(id);
            MediaCheck check = verifyMedia(snapshot, id, decode, stop.get(),
                                           k == known.constEnd() ? std::nullopt : std::optional<KnownGood>(*k),
                                           needsDownload);
            promise->addResult(Verified{id, std::move(check)});
        }
        promise->finish();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);   // behind the outputs and the operator window
    emit changed();
}

void MediaPreflight::stop()
{
    if (!m_watcher)
        return;
    *m_stop = true;
    // Its late results go nowhere; the thread ends after the file in hand.
    m_watcher->disconnect(this);
    m_watcher->deleteLater();
    m_watcher = nullptr;
}

void MediaPreflight::take(const Verified &v)
{
    m_waiting.removeOne(v.asset);
    if (v.check.status == MediaStatus::Stopped)
        return;
    m_checks.insert(v.asset, v.check);
    if (v.check.verified)
        m_knownGood.insert(v.asset, *v.check.verified);
    else
        m_knownGood.remove(v.asset);
    if (isInCloud(v.check.status)) {
        // The media library may respond with downloadsChanged(). One changed() covers both.
        m_taking = true;
        emit foundInCloud(v.asset);
        m_taking = false;
    }
    emit changed();
}

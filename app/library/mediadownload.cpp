#include "library/mediadownload.h"

#include "library/diskio.h"
#include "library/itemexport.h"
#include "library/librarybackup.h"
#include "library/libraryfiles.h"
#include "library/libraryworker.h"
#include "library/medialibrary.h"
#include "library/songlibrary.h"
#include "media/mediafiles.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"

#include <QDateTime>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLoggingCategory>
#include <QPromise>
#include <QQmlEngine>
#include <QStorageInfo>
#include <QThread>

#include <algorithm>

Q_LOGGING_CATEGORY(lcMediaDownload, "visualis.media.download")

using namespace visualis;

namespace {

// The content hashes of the media that may be needed soon. The templates' backgrounds come first, because
// any song can show them. The coming services' media follows, soonest first. A hash can be in the list twice.
QStringList hashesNeededSoon(const SongLibrary &songs, const MediaSnapshot &snapshot)
{
    QStringList hashes;
    const auto add = [&](const QUuid &asset) {
        if (const auto found = snapshot.assets.constFind(asset); found != snapshot.assets.constEnd())
            hashes << found->contentHash;
    };
    for (const Template &tmpl : songs.templates())
        add(tmpl.background.mediaAsset());

    Library &library = *songs.library();
    const QDate today = QDate::currentDate();
    QList<ServiceSummary> coming = ServiceStore(library).list();
    coming.removeIf([&today](const ServiceSummary &s) {
        return !s.date.isValid() || s.date < today || s.date > today.addDays(MediaDownload::kComingDays);
    });
    std::ranges::stable_sort(coming, {}, &ServiceSummary::date);
    for (const ServiceSummary &service : std::as_const(coming)) {
        const ItemNeeds needs = itemNeeds(library, {ExportItem::Kind::Service, service.id, service.title});
        for (const QUuid &asset : needs.media)
            add(asset);
        for (const QUuid &id : needs.presentations) {
            if (const std::optional<Presentation> deck = PresentationStore(library).load(id)) {
                for (const PresentationSlide &slide : deck->slides)
                    hashes << slide.contentHash;
            }
        }
    }
    return hashes;
}

struct Placeholder {
    QString path;
    bool thumbnail = false;
    qsizetype soon = -1;   // its place in hashesNeededSoon, or -1
    QDateTime modified;
};

// The library's files that aren't on this Mac, in the order to download them.
QList<Placeholder> findPlaceholders(const QString &folder, const QStringList &neededSoon,
                                    const MediaDownload::FileAccess &files, const std::atomic_bool &stop)
{
    QList<Placeholder> found;
    for (const MediaFile &m : mediaFiles(folder)) {
        if (stop)
            return {};
        const QString path = folder + u'/' + m.file;
        if (files.needsDownload(path))
            found << Placeholder{path, m.file == thumbnailFile(hashOf(m.file)), neededSoon.indexOf(hashOf(m.file)),
                                 QFileInfo(path).lastModified()};
    }
    std::ranges::stable_sort(found, [](const Placeholder &a, const Placeholder &b) {
        if (a.thumbnail != b.thumbnail)
            return a.thumbnail;
        if (a.soon != b.soon)
            return b.soon < 0 || (a.soon >= 0 && a.soon < b.soon);
        return a.modified > b.modified;
    });
    return found;
}

} // namespace

// The data a run's thread works with. The thread has its own copy of everything, because it can outlive
// this object.
struct MediaDownload::Job {
    QString folder;
    QStringList neededSoon;
    QSet<QString> read;   // by earlier runs
    FileAccess files;
    std::shared_ptr<const std::atomic_bool> stop;
    std::shared_ptr<const std::atomic_bool> live;
};

MediaDownload::MediaDownload(SongLibrary *songs, MediaLibrary *media, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_media(media)
    , m_files{.needsDownload = notDownloaded,
              .download = [](const QString &path, const std::atomic_bool &stop) { return hashFile(path, &stop).ok(); },
              .freeBytes = [](const QString &folder) { return QStorageInfo(folder).bytesAvailable(); }}
{
    m_next.setSingleShot(true);
    connect(&m_next, &QTimer::timeout, this, &MediaDownload::startUnlessLive);
    connect(&m_liveCheck, &QTimer::timeout, this, [this] { *m_live = isLive(); });
    m_look.setSingleShot(true);
    connect(&m_look, &QTimer::timeout, this, &MediaDownload::look);
    connect(m_media, &MediaLibrary::inCloudChanged, this, [this] {
        if (m_media->snapshot().inCloud.isEmpty())
            m_look.stop();
        else if (!m_look.isActive() && !m_looking)
            m_look.start(m_timing.look);
    });
    connect(m_media, &MediaLibrary::snapshotChanged, this, &MediaDownload::followLibrary);
    followLibrary();
}

MediaDownload::~MediaDownload()
{
    stop();
}

MediaDownload *MediaDownload::create(QQmlEngine *qml, QJSEngine *)
{
    auto *download = new MediaDownload(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                                       qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"));
    download->setLiveCheck(serviceLiveCheck(qml));
    return download;
}

void MediaDownload::setTiming(const Timing &timing)
{
    m_timing = timing;
    if (m_next.isActive())
        m_next.start(m_timing.afterOpening);
}

void MediaDownload::followLibrary()
{
    const QString folder = m_media->snapshot().folder;
    if (folder == m_folder)
        return;
    stop();
    m_next.stop();
    m_folder = folder;
    m_opened = false;
    m_progress = {};
    m_everNeeded = false;
    m_read.clear();
    updateText();
    if (!m_folder.isEmpty())
        m_next.start(m_timing.afterOpening);
}

void MediaDownload::startUnlessLive()
{
    // The run after opening starts anyway, because Visualis may have been opened just before the service.
    if (m_opened && m_progress.next != Next::RetryEvenLive && isLive())
        m_next.start(m_timing.whileLive);
    else
        start();
}

void MediaDownload::start()
{
    if (m_run || m_folder.isEmpty() || !m_songs->library())
        return;
    m_next.stop();
    m_opened = true;
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_live = std::make_shared<std::atomic_bool>(isLive());
    m_liveCheck.start(m_timing.liveCheck);
    auto promise = std::make_shared<QPromise<Progress>>();
    m_run = new QFutureWatcher<Progress>(this);
    connect(m_run, &QFutureWatcherBase::resultReadyAt, this, [this](int i) {
        m_progress = m_run->resultAt(i);
        m_everNeeded = m_everNeeded || m_progress.needed > 0;
        if (!m_progress.read.isEmpty())
            m_read.insert(m_progress.read);
        publish(m_progress);
        updateText();
    });
    connect(m_run, &QFutureWatcherBase::finished, this, &MediaDownload::finish);
    m_run->setFuture(promise->future());

    QThread *thread = QThread::create([promise, job = Job{m_folder, hashesNeededSoon(*m_songs, m_media->snapshot()),
                                                         m_read, m_files, m_stop, m_live}] {
        throttleThreadDiskIo();
        promise->start();
        downloadAll(job, [&promise](const Progress &progress) { promise->addResult(progress); });
        promise->finish();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);   // behind the outputs and the operator window
}

// Runs on the run's thread. It reports once it knows which files are needed, then after each file.
void MediaDownload::downloadAll(const Job &job, const std::function<void(const Progress &)> &report)
{
    QList<Placeholder> placeholders = findPlaceholders(job.folder, job.neededSoon, job.files, *job.stop);
    Progress progress;
    progress.folderGone = !QFileInfo::exists(job.folder);
    progress.scanned = true;
    for (const Placeholder &file : std::as_const(placeholders)) {
        if (!file.thumbnail)
            progress.states.insert(hashOf(file.path), MediaStatus::NotDownloaded);
    }
    placeholders.removeIf([&](const Placeholder &file) {
        const bool leave = file.soon < 0 && job.read.contains(file.path);
        if (leave && !file.thumbnail) {
            ++progress.inCloud;
            progress.left.insert(hashOf(file.path));
        }
        return leave;
    });
    progress.needed = int(std::ranges::count(placeholders, false, &Placeholder::thumbnail));
    report(progress);
    progress.scanned = false;
    for (const Placeholder &file : placeholders) {
        if (*job.stop)
            return;
        const int counted = file.thumbnail ? 0 : 1;
        const bool soon = file.soon >= 0;
        progress.read.clear();
        progress.states.clear();
        const auto found = [&](MediaStatus state) {
            if (!file.thumbnail)
                progress.states.insert(hashOf(file.path), state);
        };
        if (*job.live && (!soon || job.read.contains(file.path))) {
            progress.waiting += counted;
            progress.next = std::max(progress.next, Next::WhenNotLive);
        } else if (!job.files.needsDownload(file.path)) {
            progress.done += counted;   // the player or the operator downloaded it since
            found(MediaStatus::Ok);
        } else {
            const qint64 free = job.files.freeBytes(job.folder);
            if (free >= 0 && free - QFileInfo(file.path).size() < kKeepFreeBytes) {
                progress.diskFull = true;
                for (auto left = std::ranges::find(placeholders, file.path, &Placeholder::path); left != placeholders.end(); ++left) {
                    if (!left->thumbnail)
                        progress.states.insert(hashOf(left->path), MediaStatus::NoSpaceToDownload);
                }
                report(progress);
                return;
            }
            const bool read = job.files.download(file.path, *job.stop);
            if (*job.stop)
                return;
            if (read)
                progress.read = file.path;
            if (!read) {
                progress.failed += counted;
                found(MediaStatus::DownloadFailed);
                progress.next = std::max(progress.next, soon ? Next::RetryEvenLive : Next::Retry);
            } else if (!job.files.needsDownload(file.path)) {
                progress.done += counted;
                found(MediaStatus::Ok);
            } else {   // macOS removed it at once, so an early retry would only download it again
                progress.needed -= counted;
                progress.inCloud += counted;
                found(MediaStatus::NotDownloaded);
            }
        }
        report(progress);
    }
}

void MediaDownload::publish(const Progress &progress)
{
    const QHash<QString, MediaStatus> before = m_media->snapshot().inCloud;
    QHash<QString, MediaStatus> files = progress.scanned ? QHash<QString, MediaStatus>() : before;
    for (const auto &[hash, state] : progress.states.asKeyValueRange()) {
        if (!isInCloud(state))
            files.remove(hash);
        else if (progress.scanned && before.contains(hash) && !progress.left.contains(hash))
            files.insert(hash, before.value(hash));   // a failure stays until the run learns something new
        else
            files.insert(hash, state);
    }
    m_media->setInCloud(files);
}

void MediaDownload::look()
{
    const MediaSnapshot snapshot = m_media->snapshot();
    QList<QUuid> assets;
    for (const MediaAsset &asset : snapshot.assets) {
        if (snapshot.inCloud.contains(asset.contentHash))
            assets << asset.id;
    }
    if (assets.isEmpty())
        return;
    m_looking = true;
    const auto arrived = std::make_shared<QStringList>();
    QThread *thread = QThread::create([snapshot, assets, arrived, needsDownload = m_files.needsDownload] {
        for (const QUuid &asset : assets) {
            if (!needsDownload(checkMedia(snapshot, asset).path))
                *arrived << snapshot.assets[asset].contentHash;
        }
    });
    connect(thread, &QThread::finished, this, [this, arrived, folder = snapshot.folder] {
        m_looking = false;
        QHash<QString, MediaStatus> files = m_media->snapshot().inCloud;
        if (m_media->snapshot().folder == folder) {
            for (const QString &hash : std::as_const(*arrived))
                files.remove(hash);
        }
        m_media->setInCloud(files);
        if (!files.isEmpty())
            m_look.start(m_timing.look);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

void MediaDownload::stop()
{
    if (!m_run)
        return;
    *m_stop = true;
    m_liveCheck.stop();
    // Anything the thread reports after this is ignored. The thread ends when its current read returns,
    // however long that takes.
    m_run->disconnect(this);
    m_run->deleteLater();
    m_run = nullptr;
    qCInfo(lcMediaDownload) << "stopped before it ended";
}

void MediaDownload::finish()
{
    m_liveCheck.stop();
    m_run->deleteLater();
    m_run = nullptr;
    qCInfo(lcMediaDownload) << m_progress.needed << "to download," << m_progress.done << "downloaded,"
                            << m_progress.failed << "failed," << m_progress.waiting << "left until nothing is live,"
                            << m_progress.inCloud << "left in iCloud"
                            << (m_progress.diskFull ? "(not enough free space)" : "");
    updateText();
    m_next.start(m_progress.next >= Next::Retry         ? m_timing.afterFailure
                 : m_progress.next == Next::WhenNotLive ? m_timing.whileLive
                                                        : m_timing.afterRun);
}

void MediaDownload::updateText()
{
    const int left = m_progress.needed - m_progress.done - m_progress.failed - m_progress.waiting;
    QString text;
    if (m_progress.folderGone)
        text = {};
    else if (m_progress.diskFull)
        text = tr("Not enough free space to keep all media on this Mac.");
    else if (left > 0)
        text = countText(left, tr("Downloading %1 media file from iCloud…"), tr("Downloading %1 media files from iCloud…"));
    else if (m_progress.failed > 0)
        text = countText(m_progress.failed, tr("%1 media file couldn't be downloaded. Check the internet connection."),
                         tr("%1 media files couldn't be downloaded. Check the internet connection."));
    else if (m_progress.waiting > 0)
        text = countText(m_progress.waiting, tr("%1 media file will be downloaded when nothing is live."),
                         tr("%1 media files will be downloaded when nothing is live."));
    else if (m_progress.inCloud > 0)
        text = countText(m_progress.inCloud,
                         tr("%1 media file is only in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it."),
                         tr("%1 media files are only in iCloud. Visualis downloads them before the date of a service that uses them, or when you pick them."));
    else if (m_everNeeded)
        text = tr("All media is on this Mac");
    if (text == m_text)
        return;
    m_text = text;
    emit textChanged();
}

#include "library/mediadownload.h"

#include "library/diskio.h"
#include "library/libraryfiles.h"
#include "library/libraryworker.h"
#include "library/medialibrary.h"
#include "library/songlibrary.h"
#include "media/downloadorder.h"
#include "media/mediafiles.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"

#include <QFileInfo>
#include <QFutureWatcher>
#include <QLoggingCategory>
#include <QPromise>
#include <QQmlEngine>
#include <QStorageInfo>
#include <QThread>

Q_LOGGING_CATEGORY(lcMediaDownload, "visualis.media.download")

using namespace visualis;

namespace {

LibraryMedia libraryMedia(const SongLibrary &songs, const MediaSnapshot &snapshot, const QDate &today)
{
    LibraryMedia out{.snapshot = snapshot, .presentations = {}, .templateBackgrounds = {}, .services = {}};
    Library &library = *songs.library();
    const PresentationStore decks(library);
    for (const PresentationStore::Summary &summary : decks.list()) {
        if (std::optional<Presentation> deck = decks.load(summary.id))
            out.presentations << *std::move(deck);
    }
    for (const Template &tmpl : songs.templates()) {
        if (const QUuid asset = tmpl.background.mediaAsset(); !asset.isNull())
            out.templateBackgrounds << asset;
    }
    const ServiceStore services(library);
    for (const ServiceSummary &summary : services.list()) {
        if (!isComing(summary.date, today))
            continue;
        if (const std::optional<Service> service = services.load(summary.id))
            out.services << serviceMedia(*service, [&songs](const QUuid &id) { return songs.loadSong(id); });
    }
    return out;
}

} // namespace

MediaDownload::MediaDownload(SongLibrary *songs, MediaLibrary *media, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_media(media)
    , m_files{.needsDownload = notDownloaded,
              .download = readThrough,
              .freeBytes = [](const QString &folder) { return QStorageInfo(folder).bytesAvailable(); }}
{
    m_next.setSingleShot(true);
    connect(&m_next, &QTimer::timeout, this, &MediaDownload::start);
    connect(m_media, &MediaLibrary::snapshotChanged, this, &MediaDownload::followLibrary);
    followLibrary();
}

MediaDownload::~MediaDownload()
{
    stop();
}

MediaDownload *MediaDownload::create(QQmlEngine *qml, QJSEngine *)
{
    return new MediaDownload(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                             qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"));
}

void MediaDownload::setTiming(const Timing &timing)
{
    m_timing = timing;
    if (m_next.isActive())
        m_next.start(m_timing.afterOpening);
}

void MediaDownload::followLibrary()
{
    const MediaSnapshot snapshot = m_media->snapshot();
    if (snapshot.folder != m_folder) {
        stop();
        m_next.stop();
        m_folder = snapshot.folder;
        m_known.clear();
        m_progress = {};
        m_everNeeded = false;
        updateText();
        if (!m_folder.isEmpty())
            m_next.start(m_timing.afterOpening);
    }
    const QSet<QUuid> known(snapshot.assets.keyBegin(), snapshot.assets.keyEnd());
    if (!m_known.contains(known))
        m_next.start(m_timing.afterOpening);
    m_known = known;
}

void MediaDownload::start()
{
    if (m_run) {
        m_again = true;
        return;
    }
    if (m_folder.isEmpty() || !m_songs->library())
        return;
    m_next.stop();
    m_again = false;
    m_stop = std::make_shared<std::atomic_bool>(false);
    auto promise = std::make_shared<QPromise<Progress>>();
    m_run = new QFutureWatcher<Progress>(this);
    connect(m_run, &QFutureWatcherBase::resultReadyAt, this, [this](int i) {
        m_progress = m_run->resultAt(i);
        m_everNeeded = true;
        updateText();
    });
    connect(m_run, &QFutureWatcherBase::finished, this, &MediaDownload::finish);
    m_run->setFuture(promise->future());

    const QDate today = QDate::currentDate();
    QThread *thread = QThread::create([promise, media = libraryMedia(*m_songs, m_media->snapshot(), today), today,
                                       files = m_files, stop = m_stop] {
        throttleThreadDiskIo();
        promise->start();
        const QString &folder = media.snapshot.folder;
        QStringList paths;
        QHash<QString, int> filesLeft;   // by content hash
        for (const QString &file : downloadOrder(media, today)) {
            if (*stop)
                break;
            if (const QString path = containedPath(folder, file); !path.isEmpty() && files.needsDownload(path)) {
                paths << path;
                ++filesLeft[hashOf(path)];
            }
        }
        Progress progress{.needed = int(filesLeft.size())};
        if (progress.needed > 0)
            promise->addResult(progress);
        QSet<QString> failed;
        for (const QString &path : std::as_const(paths)) {
            if (*stop)
                break;
            // The preflight or the operator may have downloaded it since.
            if (files.needsDownload(path)) {
                const qint64 free = files.freeBytes(folder);
                if (free >= 0 && free - QFileInfo(path).size() < kKeepFreeBytes) {
                    progress.diskFull = true;
                    promise->addResult(progress);
                    break;
                }
                const bool read = files.download(path, *stop);
                if (*stop)
                    break;
                if (!read || files.needsDownload(path))
                    failed.insert(hashOf(path));
            }
            const QString hash = hashOf(path);
            if (--filesLeft[hash] == 0) {
                ++(failed.contains(hash) ? progress.failed : progress.done);
                promise->addResult(progress);
            }
        }
        promise->finish();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);   // behind the outputs and the operator window
}

void MediaDownload::stop()
{
    if (!m_run)
        return;
    *m_stop = true;
    if (m_run->future().resultCount() > 0)
        qCInfo(lcMediaDownload) << "stopped:" << m_progress.done << "of" << m_progress.needed << "downloaded";
    // Its late results go nowhere. The thread ends after the read in hand, whenever that is.
    m_run->disconnect(this);
    m_run->deleteLater();
    m_run = nullptr;
    m_again = false;
}

void MediaDownload::finish()
{
    if (m_run->future().resultCount() == 0)
        m_progress = {};   // nothing needed downloading
    m_run->deleteLater();
    m_run = nullptr;
    qCInfo(lcMediaDownload) << m_progress.needed << "to download," << m_progress.done << "downloaded,"
                            << m_progress.failed << "failed" << (m_progress.diskFull ? "(not enough free space)" : "");
    updateText();
    if (m_next.isActive())
        return;   // the library gained files during the run
    m_next.start(m_again                 ? m_timing.afterOpening
                 : m_progress.failed > 0 ? m_timing.afterFailure
                                         : m_timing.afterRun);
}

void MediaDownload::updateText()
{
    const int left = m_progress.needed - m_progress.done - m_progress.failed;
    QString text;
    if (m_progress.diskFull)
        text = tr("Not enough free space to keep all media on this Mac.");
    else if (left > 0)
        text = countText(left, tr("Downloading %1 media file from iCloud…"), tr("Downloading %1 media files from iCloud…"));
    else if (m_progress.failed > 0)
        text = countText(m_progress.failed, tr("%1 media file couldn't be downloaded. Check the internet connection."),
                         tr("%1 media files couldn't be downloaded. Check the internet connection."));
    else if (m_everNeeded)
        text = tr("All media is on this Mac");
    if (text == m_text)
        return;
    m_text = text;
    emit textChanged();
}

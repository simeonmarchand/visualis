#include "library/slideexporter.h"

#include "background/backgroundsource.h"
#include "library/libraryfiles.h"
#include "library/medialibrary.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/slidepictures.h"
#include "media/medialimits.h"
#include "media/mediaprobe.h"
#include "media/mediaresolve.h"
#include "output/outputcontroller.h"
#include "output/regionlayout.h"
#include "presentation/presentationsong.h"
#include "presentation/presentationstore.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QQmlEngine>
#include <QSaveFile>
#include <QSemaphore>

#include <algorithm>
#include <utility>

using namespace visualis;

namespace {

constexpr int kStopCheckMs = 50;
constexpr int kBackgroundsKept = 4;   // up to 32 MB each

// The size that text is measured at for the audience output's shape. It's 1080 pixels high. The width is even,
// so a window with two pixels to a point can draw it exactly.
QSize sizeFor(qreal aspect)
{
    QSize size = measuringSize(aspect);
    if (size.isEmpty())
        size = measuringSize(16.0 / 9.0);
    return {std::clamp(size.width() + size.width() % 2, 2, medialimits::kTextureSide), size.height()};
}

struct Background {
    SlideBackdrop backdrop;
    QString problem;   // why its file can't be used
};

// Decodes the export's backgrounds. Each is decoded once, unless the slides alternate between many. Runs on
// the worker, and gives up soon after `stop` turns true.
class Backgrounds
{
public:
    Backgrounds(MediaSnapshot media, QSize size, const std::atomic_bool &stop)
        : m_media(std::move(media)), m_size(size), m_stop(stop) {}

    Background get(const BackgroundRef &ref)
    {
        if (ref.mediaAsset().isNull())
            return {.backdrop = {.color = ref.color()}};
        const auto kept = std::ranges::find(m_kept, ref.mediaAsset(), &std::pair<QUuid, Background>::first);
        if (kept != m_kept.end())
            std::rotate(m_kept.begin(), kept, kept + 1);
        else
            m_kept.prepend({ref.mediaAsset(), decode(ref.mediaAsset())});
        if (m_kept.size() > kBackgroundsKept)
            m_kept.removeLast();
        return m_kept.first().second;
    }

private:
    Background decode(const QUuid &asset)
    {
        const MediaCheck file = checkMedia(m_media, asset);
        Background out{.backdrop = {.scaling = file.scaling, .kind = file.kind}, .problem = file.message};
        if (!file.ok())
            return out;
        QString why;
        if (file.kind == MediaAsset::Kind::Video) {
            out.backdrop.image = videoFrame(file.path, m_size, why, &m_stop);
        } else {
            StillImage still = decodeStill(file.path, m_size);
            out.backdrop.image = std::move(still.image);
            why = still.error;
        }
        if (out.backdrop.image.isNull())
            out.problem = QStringLiteral("\"%1\" can't be shown: %2.").arg(m_media.assets.value(asset).originalName, why);
        else
            out.backdrop.imageId = ++m_decoded;
        return out;
    }

    const MediaSnapshot m_media;
    const QSize m_size;
    const std::atomic_bool &m_stop;
    QList<std::pair<QUuid, Background>> m_kept;   // the last one used is first
    int m_decoded = 0;
};

// Compresses in half the time of the default setting, which takes up most of an export. The files are about
// 60% larger, and the pixels are the same.
constexpr int kPngQuality = 80;

// Writes `picture` to a new file. Returns the reason if it fails, or "" if it succeeds.
QString writePng(const QImage &picture, const QString &path)
{
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !picture.save(&buffer, "PNG", kPngQuality))
        return QStringLiteral("the picture couldn't be made");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.commit())
        return file.errorString();
    return {};
}

} // namespace

struct SlideExporter::Request {
    // The answer. The worker reads it after acquiring `ready`.
    struct Drawn {
        QSemaphore ready;
        QImage picture;    // null when the slide couldn't be drawn
        QString problem;
    };

    int number = 0;   // 1 for the first slide
    int count = 0;
    Content content;
    SlideBackdrop backdrop;
    std::shared_ptr<Drawn> drawn;
};

struct SlideExporter::Result {
    bool cancelled = false;
    QString error;
    QString folder;
    int written = 0;
    QStringList problems;
};

SlideExporter::SlideExporter(SongLibrary *songs, ServiceList *services, MediaLibrary *media, OutputController *outputs,
                             QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_services(services)
    , m_media(media)
    , m_outputs(outputs)
{
    connect(&m_drawer, &SlideDrawer::drawn, this, &SlideExporter::answer);
    connect(&m_drawer, &SlideDrawer::waitingChanged, this, &SlideExporter::showProgress);
    if (songs) {
        connect(songs, &SongLibrary::libraryChanged, this, [this] {
            const Library *library = m_songs->library();
            if (m_worker && (!library || library->databasePath() != m_database))
                stop(tr("The export stopped because its library was closed."));
        });
    }
}

SlideExporter::~SlideExporter()
{
    m_worker.reset();   // first, while the job can still find what it uses
}

SlideExporter *SlideExporter::create(QQmlEngine *qml, QJSEngine *)
{
    auto *exporter = new SlideExporter(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                                       qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                                       qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"),
                                       qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"));
    exporter->m_drawer.addImageProvider(qml);
    return exporter;
}

SlidePictures SlideExporter::picturesOf(ExportItem::Kind kind, const QUuid &id, const QString &title) const
{
    const SlidePictures gone{.title = title, .problems = {tr("%1: it isn't in the library any more").arg(title)}};
    switch (kind) {
    case ExportItem::Kind::Service:
        if (const auto service = m_services->renderedService(id))
            return servicePictures(service->service, service->items);
        return gone;
    case ExportItem::Kind::Song:
        if (const std::optional<Song> song = m_songs->loadSong(id))
            return songPictures(*song, m_songs->templates(), m_songs->ccliLicense());
        return gone;
    case ExportItem::Kind::Presentation:
        if (const std::optional<Presentation> deck = PresentationStore(*m_songs->library()).load(id)) {
            // Matches how ServiceList renders the item that is made when the presentation is added to a service.
            ServiceItem item;
            item.id = QUuid::createUuid();
            item.kind = ServiceItem::Kind::Presentation;
            item.title = deck->title;
            item.ref = id;
            return itemPictures(liveItem(item, presentationSong(item, *deck, m_songs->library()->mediaPath()),
                                         m_songs->templates(), m_songs->ccliLicense()));
        }
        return gone;
    case ExportItem::Kind::Template:
        break;   // a template has no slides of its own
    }
    return {.title = title};
}

bool SlideExporter::exportItem(ExportItem::Kind kind, const QString &id, const QString &title, const QUrl &folder)
{
    if (m_worker || !folder.isLocalFile() || !m_songs || !m_services || !m_media || !m_songs->library())
        return false;
    const QHash<QUuid, QString> unsaved = m_songs->unsavedEdits();   // first, because it can save typing
    const SlidePictures pictures = picturesOf(kind, QUuid::fromString(id), title);
    m_folder.clear();
    if (pictures.pictures.isEmpty()) {
        end(Status::Failed, tr("Export failed"),
            QStringList{tr("There are no slides to export."), pictures.problems.join(u'\n')}.join(u'\n').trimmed(),
            true);
        return true;
    }
    m_unsaved = SongLibrary::unsavedLines(unsaved, [&](const QUuid &used) { return pictures.uses.contains(used); });
    m_stopped.clear();
    m_database = m_songs->library()->databasePath();
    const QSize size = sizeFor(m_outputs ? m_outputs->audienceAspect() : 0);
    m_drawer.begin(size);

    // The worker can briefly outlive this object when Visualis quits, so it holds no plain pointer to it.
    const auto draw = [self = QPointer(this)](const Request &request) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, request] {
            if (self)
                self->draw(request);
        }, Qt::QueuedConnection);
    };
    m_result = std::make_shared<Result>();
    m_worker = std::make_unique<LibraryWorker>(
        [result = m_result, pictures, media = m_media->snapshot(), size, draw,
         parent = QDir::cleanPath(folder.toLocalFile())](const std::atomic_bool &stop) {
            writePictures(pictures, media, size, parent, draw, *result, stop);
        },
        m_beforeExport);
    connect(m_worker.get(), &LibraryWorker::finished, this, &SlideExporter::finish);
    m_title = tr("Exporting the %1's slides").arg(kindName(kind));
    m_report = tr("0 of %1").arg(pictures.pictures.size());
    m_status = Status::Running;
    m_hasProblems = false;
    emit reportChanged();
    emit statusChanged();
    return true;
}

void SlideExporter::writePictures(const SlidePictures &pictures, const MediaSnapshot &media, QSize size,
                                  const QString &parent, const std::function<void(const Request &)> &draw,
                                  Result &result, const std::atomic_bool &stop)
{
    result.problems = pictures.problems;
    StagedFolder staged(parent, QStringLiteral("Visualis Slides ") + fileNameStem(pictures.title));
    if (result.error = staged.error(); !result.error.isEmpty())
        return;
    Backgrounds backgrounds(media, size, stop);
    QSet<QUuid> reported;   // backgrounds
    int number = 0;
    for (const SlidePicture &slide : pictures.pictures) {
        if ((result.cancelled = stop))
            return;
        const Background background = backgrounds.get(slide.background);
        if ((result.cancelled = stop))   // while a video was read
            return;
        if (!background.problem.isEmpty() && !reported.contains(slide.background.mediaAsset())) {
            reported << slide.background.mediaAsset();
            result.problems << tr("%1: its background is black. %2").arg(slide.name(), background.problem);
        }
        const auto drawn = std::make_shared<Request::Drawn>();
        draw({++number, int(pictures.pictures.size()), slide.content, background.backdrop, drawn});
        while (!drawn->ready.tryAcquire(1, kStopCheckMs)) {
            if ((result.cancelled = stop))
                return;
        }
        if (!drawn->problem.isEmpty())
            result.problems << tr("%1: %2").arg(slide.name(), drawn->problem);
        if (drawn->picture.isNull())
            continue;
        if (const QString why = writePng(drawn->picture, QDir(staged.path()).filePath(slide.fileName)); !why.isEmpty()) {
            result.error = tr("%1 couldn't be written: %2").arg(slide.fileName, why);
            return;
        }
        ++result.written;
    }
    if (result.written == 0) {
        result.error = tr("none of the slides could be drawn");
        return;
    }
    if ((result.cancelled = stop))
        return;
    result.folder = staged.publish();
    if (result.folder.isEmpty())
        result.error = tr("the folder \"%1\" couldn't be created").arg(staged.name());
}

void SlideExporter::draw(const Request &request)
{
    if (!m_worker || m_worker->stopping())
        return;
    m_request = std::make_unique<Request>(request);
    showProgress();
    m_drawer.draw(request.content, request.backdrop);
}

void SlideExporter::answer(const QImage &picture, const QString &problem)
{
    const std::unique_ptr<Request> request = std::move(m_request);
    request->drawn->picture = picture;
    request->drawn->problem = problem;
    request->drawn->ready.release();
}

void SlideExporter::showProgress()
{
    if (!m_request)
        return;
    m_report = tr("%1 of %2").arg(m_request->number).arg(m_request->count);
    if (m_drawer.waiting())
        m_report += tr(". Waiting: Visualis can only draw the slides while its window can be seen.");
    emit reportChanged();
}

void SlideExporter::cancel()
{
    stop(tr("The export was cancelled."));
}

void SlideExporter::stop(const QString &why)
{
    if (!m_worker || m_worker->stopping())
        return;
    m_stopped = why;
    m_drawer.cancel();
    m_request.reset();   // the worker stops waiting for it
    m_worker->stop();
}

void SlideExporter::showFolder() const
{
    if (!m_folder.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_folder));
}

void SlideExporter::finish()
{
    m_worker.reset();   // the job has returned: no wait
    const Result result = *std::exchange(m_result, {});
    m_drawer.end();
    m_request.reset();
    m_folder = result.folder;
    if (result.cancelled) {
        end(Status::Cancelled, tr("Export cancelled"), m_stopped, false);
        return;
    }
    QStringList report{result.error.isEmpty()
                           ? tr("Exported %1.").arg(countText(result.written, tr("%1 picture"), tr("%1 pictures")))
                           : tr("The export failed: %1").arg(result.error)};
    const QStringList problems = result.problems + m_unsaved;
    if (!problems.isEmpty())
        report << tr("Some things aren't in the pictures:") << problems;
    if (result.error.isEmpty())
        end(Status::Done, tr("Slides exported"), report.join(u'\n'), !problems.isEmpty());
    else
        end(Status::Failed, tr("Export failed"), report.join(u'\n'), !problems.isEmpty());
}

void SlideExporter::end(Status status, const QString &title, const QString &report, bool hasProblems)
{
    m_title = title;
    m_report = report;
    m_hasProblems = hasProblems;
    m_status = status;
    emit reportChanged();
    emit statusChanged();
}

#include "library/slideexporter.h"

#include "background/backgroundsource.h"
#include "library/libraryfiles.h"
#include "library/medialibrary.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/slidepictures.h"
#include "media/mediaprobe.h"
#include "media/mediaresolve.h"
#include "output/outputcontroller.h"
#include "presentation/presentationsong.h"
#include "presentation/presentationstore.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QMutex>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSemaphore>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace visualis;
using namespace std::chrono_literals;

namespace {

constexpr int kPictureHeight = 1080;
constexpr int kMaxWidth = 8192;       // the widest texture that every Metal GPU takes
constexpr auto kCheckEvery = 100ms;
constexpr int kStopCheckMs = 50;
constexpr int kBackgroundsKept = 4;   // up to 32 MB each

const QString kProvider = QStringLiteral("slideexport");

// 1080 pixels high, in the audience output's shape. The width is even, so a window with two pixels to a point
// can draw it exactly.
QSize sizeFor(qreal aspect)
{
    if (!std::isfinite(aspect) || aspect <= 0)
        aspect = 16.0 / 9.0;
    return {std::clamp(2 * qRound(aspect * kPictureHeight / 2), 2, kMaxWidth), kPictureHeight};
}

// A slide's background, ready to draw. Black when it has neither a color nor an image.
struct Background {
    QString color;
    QImage image;
    QString imageId;   // for the image provider; empty without an image
    MediaAsset::Scaling scaling = MediaAsset::Scaling::Default;
    MediaAsset::Kind kind = MediaAsset::Kind::Image;
    QString problem;   // why its file can't be used
};

// Decodes the export's backgrounds, each one once unless the slides alternate between many. Runs on the worker.
class Backgrounds
{
public:
    Backgrounds(MediaSnapshot media, QSize size) : m_media(std::move(media)), m_size(size) {}

    Background get(const BackgroundRef &ref)
    {
        if (ref.mediaAsset().isNull())
            return {.color = ref.color()};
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
        Background out{.scaling = file.scaling, .kind = file.kind, .problem = file.message};
        if (!file.ok())
            return out;
        QString why;
        if (file.kind == MediaAsset::Kind::Video) {
            out.image = videoFrame(file.path, m_size, why);
        } else {
            StillImage still = decodeStill(file.path, m_size);
            out.image = std::move(still.image);
            why = still.error;
        }
        if (out.image.isNull())
            out.problem = QStringLiteral("\"%1\" can't be shown: %2.").arg(m_media.assets.value(asset).originalName, why);
        else
            out.imageId = QString::number(++m_decoded);
        return out;
    }

    const MediaSnapshot m_media;
    const QSize m_size;
    QList<std::pair<QUuid, Background>> m_kept;   // the last one used is first
    int m_decoded = 0;
};

// Halves the time of the default compression, which takes most of an export's. The files are about half as
// large again, and the pixels are the same.
constexpr int kPngQuality = 80;

// Writes `picture` to a new file. Returns why it couldn't, or "".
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

// Hands the worker's decoded background to the canvas's Image, which asks for it by id from another thread.
class SlideBackgroundProvider
{
public:
    void set(const QString &id, const QImage &image)
    {
        const QMutexLocker lock(&m_mutex);
        m_id = id;
        m_image = image;
    }
    QImage get(const QString &id) const
    {
        const QMutexLocker lock(&m_mutex);
        return id == m_id ? m_image : QImage();
    }

private:
    mutable QMutex m_mutex;
    QString m_id;
    QImage m_image;
};

namespace {

// The engine owns and deletes this one, so it shares the images with the exporter.
class ProviderForEngine : public QQuickImageProvider
{
public:
    explicit ProviderForEngine(std::shared_ptr<SlideBackgroundProvider> images)
        : QQuickImageProvider(QQuickImageProvider::Image), m_images(std::move(images)) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QImage image = m_images->get(id);
        if (size)
            *size = image.size();
        return image;
    }

private:
    std::shared_ptr<SlideBackgroundProvider> m_images;
};

} // namespace

struct SlideExporter::Request {
    // The answer. The worker reads it after acquiring `ready`.
    struct Drawn {
        QSemaphore ready;
        QImage picture;    // null when the slide couldn't be drawn
        QString problem;
    };

    int index = 0;
    int count = 0;
    Content content;
    Background background;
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
    , m_backgrounds(std::make_shared<SlideBackgroundProvider>())
{
    m_check.setInterval(kCheckEvery);
    connect(&m_check, &QTimer::timeout, this, &SlideExporter::checkLimits);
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
    qml->addImageProvider(kProvider, new ProviderForEngine(exporter->m_backgrounds));
    return exporter;
}

SlidePictures SlideExporter::picturesOf(ExportItem::Kind kind, const QUuid &id, const QString &title,
                                        MediaSnapshot &media) const
{
    media = m_media->snapshot();
    const SlidePictures gone{.title = title, .problems = {tr("%1: it isn't in the library any more").arg(title)}};
    switch (kind) {
    case ExportItem::Kind::Service:
        if (const auto service = m_services->renderedService(id)) {
            media = service->media;
            return servicePictures(service->service, service->items);
        }
        return gone;
    case ExportItem::Kind::Song:
        if (const std::optional<Song> song = m_songs->loadSong(id))
            return songPictures(*song, m_songs->templates(), m_songs->ccliLicense());
        return gone;
    case ExportItem::Kind::Presentation:
        if (const std::optional<Presentation> deck = PresentationStore(*m_songs->library()).load(id)) {
            // As ServiceList renders the item that adding the presentation to a service makes.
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
    if (m_worker || !folder.isLocalFile() || !m_songs || !m_songs->library())
        return false;
    const QHash<QUuid, QString> unsaved = m_songs->unsavedEdits();   // first, because it can save typing
    MediaSnapshot media;
    const SlidePictures pictures = picturesOf(kind, QUuid::fromString(id), title, media);
    m_folder.clear();
    if (pictures.pictures.isEmpty()) {
        end(Status::Failed, tr("Export failed"),
            QStringList{tr("There are no slides to export."), pictures.problems.join(u'\n')}.join(u'\n').trimmed());
        return true;
    }
    m_unsaved.clear();
    for (const QUuid &used : pictures.uses) {
        if (unsaved.contains(used))
            m_unsaved << tr("%1: the latest changes aren't saved yet").arg(unsaved.value(used));
    }
    m_unsaved.sort();
    m_stopped.clear();
    m_hiddenSince.invalidate();
    m_waiting = false;
    ++m_exports;
    m_database = m_songs->library()->databasePath();
    m_size = sizeFor(m_outputs ? m_outputs->audienceAspect() : 0);

    // The worker can outlive this object by a moment when Visualis quits, so it holds no plain pointer to it.
    const auto draw = [self = QPointer(this)](Request request) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, request = std::move(request)] {
            if (self)
                self->draw(request);
        }, Qt::QueuedConnection);
    };
    m_result = std::make_shared<Result>();
    m_worker = std::make_unique<LibraryWorker>(
        [result = m_result, pictures, media, size = m_size, draw,
         parent = QDir::cleanPath(folder.toLocalFile())](const std::atomic_bool &stop) {
            result->problems = pictures.problems;
            StagedFolder staged(parent, QStringLiteral("Visualis Slides ") + fileNameStem(pictures.title));
            if (result->error = staged.error(); !result->error.isEmpty())
                return;
            Backgrounds backgrounds(media, size);
            QSet<QUuid> reported;   // backgrounds
            for (qsizetype i = 0; i < pictures.pictures.size(); ++i) {
                const SlidePicture &slide = pictures.pictures[i];
                if ((result->cancelled = stop))
                    return;
                const Background background = backgrounds.get(slide.background);
                if (!background.problem.isEmpty() && !reported.contains(slide.background.mediaAsset())) {
                    reported << slide.background.mediaAsset();
                    result->problems << tr("%1: its background is black. %2").arg(slide.name(), background.problem);
                }
                const auto drawn = std::make_shared<Request::Drawn>();
                draw({int(i), int(pictures.pictures.size()), slide.content, background, drawn});
                while (!drawn->ready.tryAcquire(1, kStopCheckMs)) {
                    if ((result->cancelled = stop))
                        return;
                }
                if (!drawn->problem.isEmpty())
                    result->problems << tr("%1: %2").arg(slide.name(), drawn->problem);
                if (drawn->picture.isNull())
                    continue;
                if (const QString why = writePng(drawn->picture, QDir(staged.path()).filePath(slide.fileName));
                    !why.isEmpty()) {
                    result->error = tr("%1 couldn't be written: %2").arg(slide.fileName, why);
                    return;
                }
                ++result->written;
            }
            if (result->written == 0) {
                result->error = tr("none of the slides could be drawn");
                return;
            }
            if ((result->cancelled = stop))
                return;
            result->folder = staged.publish();
            if (result->folder.isEmpty())
                result->error = tr("the folder \"%1\" couldn't be created").arg(staged.name());
        },
        m_beforeExport);
    connect(m_worker.get(), &LibraryWorker::finished, this, &SlideExporter::finish);
    m_title = tr("Exporting the %1's slides").arg(kindName(kind));
    m_report = tr("0 of %1").arg(pictures.pictures.size());
    m_status = Status::Running;
    emit slideChanged();
    emit reportChanged();
    emit statusChanged();
    return true;
}

void SlideExporter::draw(const Request &request)
{
    if (!m_worker || m_worker->stopping())
        return;
    ++m_drawing;
    m_grabbing = false;
    m_drawingSince.start();
    const Background &background = request.background;
    // The export's number keeps QML from showing the last export's image for the same id.
    const QString imageId = background.imageId.isEmpty() ? QString() : QStringLiteral("%1-%2").arg(m_exports).arg(background.imageId);
    m_backgrounds->set(imageId, background.image);
    m_content = request.content;
    m_backgroundColor = background.color;
    m_background = {{"thumbnail", imageId.isEmpty() ? QUrl() : QUrl(QStringLiteral("image://%1/%2").arg(kProvider, imageId))},
                    {"scaling", scalingName(background.scaling)},
                    {"kind", kindName(background.kind)}};
    emit slideChanged();
    // Only now, because the canvas can stop loading for a moment while it takes these properties one by one.
    m_request = std::make_unique<Request>(request);
    showProgress(m_waiting);
    m_check.start();
    grabWhenReady();
}

void SlideExporter::setLimits(std::chrono::milliseconds slide, std::chrono::milliseconds hidden)
{
    m_slideLimit = slide;
    m_hiddenLimit = hidden;
}

void SlideExporter::setCanvas(QQuickItem *canvas)
{
    if (canvas == m_canvas)
        return;
    if (m_canvas)
        disconnect(m_canvas, nullptr, this, nullptr);
    m_canvas = canvas;
    if (m_canvas)
        connect(m_canvas, SIGNAL(loadingChanged()), this, SLOT(grabWhenReady()));
    emit canvasChanged();
    grabWhenReady();
}

void SlideExporter::grabWhenReady()
{
    const QQuickWindow *window = m_canvas ? m_canvas->window() : nullptr;
    if (!m_request || m_grabbing || !window || !window->isExposed() || m_canvas->property("loading").toBool())
        return;
    // Qt multiplies the size by the window's pixel ratio.
    const QSharedPointer<QQuickItemGrabResult> grab =
        m_canvas->grabToImage(m_size / window->effectiveDevicePixelRatio());
    if (!grab)
        return;   // checkLimits tries again
    m_grabbing = true;
    // The connection keeps the grab alive until it's drawn, though its slide may have timed out by then.
    connect(grab.get(), &QQuickItemGrabResult::ready, this, [this, grab, drawing = m_drawing] {
        QMetaObject::invokeMethod(this, [grab] {}, Qt::QueuedConnection);   // so it isn't deleted by its own signal
        if (drawing != m_drawing || !m_request)
            return;
        const bool imageMissing = m_canvas && m_canvas->property("imageFailed").toBool();
        deliver(grab->image(), imageMissing ? tr("its picture is missing or damaged") : QString());
    }, Qt::SingleShotConnection);
}

void SlideExporter::checkLimits()
{
    const QQuickWindow *window = m_canvas ? m_canvas->window() : nullptr;
    if (window && window->isExposed()) {
        m_hiddenSince.invalidate();
        if (m_waiting)
            showProgress(false);
        if (m_drawingSince.durationElapsed() > m_slideLimit)
            deliver({}, tr("it took too long to draw"));
        else
            grabWhenReady();
        return;
    }
    if (!m_waiting)
        showProgress(true);
    // Once the wait is over, the slides that are left fail at once, unless the window comes back.
    if (!m_hiddenSince.isValid())
        m_hiddenSince.start();
    if (m_hiddenSince.durationElapsed() > m_hiddenLimit)
        deliver({}, tr("it wasn't drawn, because the Visualis window was minimized or covered"));
    else
        m_drawingSince.start();
}

void SlideExporter::showProgress(bool waiting)
{
    m_waiting = waiting;
    m_report = tr("%1 of %2").arg(m_request->index + 1).arg(m_request->count);
    if (waiting)
        m_report += tr(". Waiting: Visualis can only draw the slides while its window can be seen.");
    emit reportChanged();
}

void SlideExporter::deliver(QImage picture, const QString &problem)
{
    m_check.stop();
    m_grabbing = false;
    const std::unique_ptr<Request> request = std::move(m_request);
    if (!picture.isNull()) {
        picture.setDevicePixelRatio(1);
        if (picture.size() != m_size)   // a fractional pixel ratio
            picture = picture.scaled(m_size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        picture.convertTo(QImage::Format_RGB32);   // the audience sees no transparency
    }
    request->drawn->problem = picture.isNull() && problem.isEmpty() ? tr("it couldn't be drawn") : problem;
    request->drawn->picture = std::move(picture);
    request->drawn->ready.release();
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
    m_check.stop();
    m_request.reset();   // the worker has stopped waiting for it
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
    m_check.stop();
    m_request.reset();
    m_backgrounds->set({}, {});
    m_content = {};
    m_background.clear();
    m_backgroundColor.clear();
    emit slideChanged();

    m_folder = result.folder;
    if (result.cancelled) {
        end(Status::Cancelled, tr("Export cancelled"), m_stopped);
        return;
    }
    QStringList report{result.error.isEmpty()
                           ? tr("Exported %1.").arg(countText(result.written, tr("%1 picture"), tr("%1 pictures")))
                           : tr("The export failed: %1").arg(result.error)};
    if (const QStringList problems = result.problems + m_unsaved; !problems.isEmpty())
        report << tr("Some things aren't in the pictures:") << problems;
    if (result.error.isEmpty())
        end(Status::Done, tr("Slides exported"), report.join(u'\n'));
    else
        end(Status::Failed, tr("Export failed"), report.join(u'\n'));
}

void SlideExporter::end(Status status, const QString &title, const QString &report)
{
    m_title = title;
    m_report = report;
    m_status = status;
    emit reportChanged();
    emit statusChanged();
}

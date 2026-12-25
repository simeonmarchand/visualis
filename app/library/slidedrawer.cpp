#include "library/slidedrawer.h"

#include <QMutex>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItemGrabResult>
#include <QQuickWindow>

#include <utility>

using namespace visualis;
using namespace std::chrono_literals;

namespace {
constexpr auto kCheckEvery = 100ms;
const QString kProvider = QStringLiteral("slideexport");
}

// Gives the backdrop's image to the canvas's Image, which requests it by id from another thread.
class SlideBackgroundImage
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

// The engine owns and deletes this object, so the object shares the image with the drawer.
class ImageProvider : public QQuickImageProvider
{
public:
    explicit ImageProvider(std::shared_ptr<SlideBackgroundImage> image)
        : QQuickImageProvider(QQuickImageProvider::Image), m_image(std::move(image)) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QImage image = m_image->get(id);
        if (size)
            *size = image.size();
        return image;
    }

private:
    std::shared_ptr<SlideBackgroundImage> m_image;
};

} // namespace

SlideDrawer::SlideDrawer(QObject *parent) : QObject(parent), m_image(std::make_shared<SlideBackgroundImage>())
{
    m_check.setInterval(kCheckEvery);
    connect(&m_check, &QTimer::timeout, this, &SlideDrawer::checkLimits);
}

SlideDrawer::~SlideDrawer() = default;

void SlideDrawer::addImageProvider(QQmlEngine *qml)
{
    qml->addImageProvider(kProvider, new ImageProvider(m_image));
}

void SlideDrawer::begin(QSize pictureSize)
{
    ++m_exports;
    m_size = pictureSize;
    m_hiddenSince.invalidate();
    m_waiting = false;
    emit slideChanged();
}

void SlideDrawer::draw(const Content &content, const SlideBackdrop &backdrop)
{
    cancel();
    ++m_slide;
    // The export's number stops QML from showing the last export's image for the same id.
    const QString imageId = backdrop.imageId == 0 ? QString() : QStringLiteral("%1-%2").arg(m_exports).arg(backdrop.imageId);
    m_image->set(imageId, backdrop.image);
    m_content = content;
    m_backgroundColor = backdrop.color;
    m_background = {{"thumbnail", imageId.isEmpty() ? QUrl() : QUrl(QStringLiteral("image://%1/%2").arg(kProvider, imageId))},
                    {"scaling", scalingName(backdrop.scaling)},
                    {"kind", kindName(backdrop.kind)}};
    emit slideChanged();
    // This is set last, because the canvas can briefly stop loading while it takes these properties one by one.
    m_drawing = true;
    m_drawingSince.start();
    m_check.start();
    grabWhenReady();
}

void SlideDrawer::cancel()
{
    m_check.stop();
    m_drawing = false;
    m_grabbing = false;
}

void SlideDrawer::end()
{
    cancel();
    m_image->set({}, {});
    m_content = {};
    m_background.clear();
    m_backgroundColor.clear();
    emit slideChanged();
}

void SlideDrawer::setCanvas(SlideExportItem *canvas)
{
    if (canvas == m_canvas)
        return;
    if (m_canvas)
        disconnect(m_canvas, nullptr, this, nullptr);
    m_canvas = canvas;
    if (m_canvas)
        connect(m_canvas, &SlideExportItem::loadingChanged, this, &SlideDrawer::grabWhenReady);
    emit canvasChanged();
    grabWhenReady();
}

void SlideDrawer::setLimits(std::chrono::milliseconds slide, std::chrono::milliseconds hidden)
{
    m_slideLimit = slide;
    m_hiddenLimit = hidden;
}

bool SlideDrawer::onScreen()
{
    const QQuickWindow *window = m_canvas ? m_canvas->window() : nullptr;
    if (!window || !window->isExposed())
        return false;
    m_hiddenSince.invalidate();
    setWaiting(false);
    return true;
}

void SlideDrawer::grabWhenReady()
{
    if (!m_drawing || m_grabbing || !onScreen() || m_canvas->loading())
        return;
    // Qt multiplies the size by the window's pixel ratio.
    const QSharedPointer<QQuickItemGrabResult> grab =
        m_canvas->grabToImage(m_size / m_canvas->window()->effectiveDevicePixelRatio());
    if (!grab)
        return;   // checkLimits tries again
    m_grabbing = true;
    // The connection keeps the grab alive until it's drawn. Its slide may have timed out by then.
    connect(grab.get(), &QQuickItemGrabResult::ready, this, [this, grab, slide = m_slide] {
        QMetaObject::invokeMethod(this, [grab] {}, Qt::QueuedConnection);   // so it isn't deleted by its own signal
        if (slide != m_slide || !m_drawing)
            return;
        const bool imageMissing = m_canvas && m_canvas->imageFailed();
        finish(grab->image(), imageMissing ? tr("its picture is missing or damaged") : QString());
    }, Qt::SingleShotConnection);
}

void SlideDrawer::checkLimits()
{
    if (onScreen()) {
        if (m_drawingSince.durationElapsed() > m_slideLimit)
            finish({}, tr("it took too long to draw"));
        else
            grabWhenReady();
        return;
    }
    setWaiting(true);
    // After the wait ends, the remaining slides fail immediately unless the window is on screen again.
    if (!m_hiddenSince.isValid())
        m_hiddenSince.start();
    if (m_hiddenSince.durationElapsed() > m_hiddenLimit)
        finish({}, tr("it wasn't drawn, because the Visualis window was minimized or covered"));
    else
        m_drawingSince.start();
}

void SlideDrawer::finish(QImage picture, const QString &problem)
{
    cancel();
    if (!picture.isNull()) {
        picture.setDevicePixelRatio(1);
        if (picture.size() != m_size)   // a fractional pixel ratio
            picture = picture.scaled(m_size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        picture.convertTo(QImage::Format_RGB32);   // the audience sees no transparency
    }
    emit drawn(picture, picture.isNull() && problem.isEmpty() ? tr("it couldn't be drawn") : problem);
}

void SlideDrawer::setWaiting(bool waiting)
{
    if (m_waiting == waiting)
        return;
    m_waiting = waiting;
    emit waitingChanged();
}

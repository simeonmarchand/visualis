#pragma once

#include "live/liveitem.h"
#include "media/mediaasset.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <chrono>
#include <memory>
#include <optional>

class QQmlEngine;
class SlideBackgroundImage;

// What's behind an exported slide. Black when it has neither a color nor an image.
struct SlideBackdrop {
    QString color;     // "#RRGGBB"
    QImage image;
    int imageId = 0;   // tells the export's images apart; 0 without an image
    visualis::MediaAsset::Scaling scaling = visualis::MediaAsset::Scaling::Default;
    visualis::MediaAsset::Kind kind = visualis::MediaAsset::Kind::Image;
};

// The item that SlideExportCanvas draws a slide in, with the picture's size.
class SlideExportItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    // Whether an image of the slide is still loading, and whether the slide's own image couldn't be loaded.
    Q_PROPERTY(bool loading MEMBER m_loading NOTIFY loadingChanged)
    Q_PROPERTY(bool imageFailed MEMBER m_imageFailed NOTIFY imageFailedChanged)

public:
    using QQuickItem::QQuickItem;
    bool loading() const { return m_loading; }
    bool imageFailed() const { return m_imageFailed; }

signals:
    void loadingChanged();
    void imageFailedChanged();

private:
    bool m_loading = false;
    bool m_imageFailed = false;
};

// Draws one slide at a time into a picture, for SlideExporter (#606). It gives the slide to SlideExportCanvas,
// which draws it unseen in the operator window, and grabs it there.
class SlideDrawer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("SlideExporter has it")
    // The slide to draw. `background` is SlideImage.backgroundAsset.
    Q_PROPERTY(QSize pictureSize READ pictureSize NOTIFY slideChanged)
    Q_PROPERTY(visualis::Content content READ content NOTIFY slideChanged)
    Q_PROPERTY(QVariantMap background READ background NOTIFY slideChanged)
    Q_PROPERTY(QString backgroundColor READ backgroundColor NOTIFY slideChanged)
    // SlideExportCanvas sets this.
    Q_PROPERTY(SlideExportItem *canvas READ canvas WRITE setCanvas NOTIFY canvasChanged)

public:
    // How long a slide may take to draw, and how long to wait for an operator window that is minimized or
    // covered, because macOS draws nothing in one.
    static constexpr std::chrono::milliseconds kSlideLimit{10'000};
    static constexpr std::chrono::milliseconds kHiddenLimit{5 * 60'000};

    explicit SlideDrawer(QObject *parent = nullptr);
    ~SlideDrawer() override;
    // Lets the canvas load the backdrops' images. Call it once, before the first slide.
    void addImageProvider(QQmlEngine *qml);

    // Prepares for an export's slides, which are `pictureSize` pixels large.
    void begin(QSize pictureSize);
    // Starts drawing a slide. drawn() follows, but never during this call.
    void draw(const visualis::Content &content, const SlideBackdrop &backdrop);
    // Stops drawing. drawn() doesn't follow.
    void cancel();
    // Stops drawing and lets go of the last slide.
    void end();

    // Whether the slide waits for the operator window to be on screen.
    bool waiting() const { return m_waiting; }
    QSize pictureSize() const { return m_size; }
    visualis::Content content() const { return m_content; }
    QVariantMap background() const { return m_background; }
    QString backgroundColor() const { return m_backgroundColor; }
    SlideExportItem *canvas() const { return m_canvas; }
    void setCanvas(SlideExportItem *canvas);
    void setLimits(std::chrono::milliseconds slide, std::chrono::milliseconds hidden);   // for tests

signals:
    // `picture` is null when the slide couldn't be drawn. `problem` says why, or what the picture lacks.
    void drawn(const QImage &picture, const QString &problem);
    void waitingChanged();
    void slideChanged();
    void canvasChanged();

private:
    void grabWhenReady();
    void checkLimits();
    void finish(QImage picture, const QString &problem);
    void setWaiting(bool waiting);

    std::shared_ptr<SlideBackgroundImage> m_image;   // the engine's image provider reads from it
    QPointer<SlideExportItem> m_canvas;
    int m_exports = 0;                // how many have begun
    QSize m_size;
    visualis::Content m_content;
    QVariantMap m_background;
    QString m_backgroundColor;

    bool m_drawing = false;
    bool m_grabbing = false;
    quint64 m_slide = 0;              // tells a late grab from the current slide's
    bool m_waiting = false;
    QTimer m_check;                   // runs while a slide is being drawn
    QElapsedTimer m_drawingSince;     // restarts while the window isn't on screen
    QElapsedTimer m_hiddenSince;      // valid while it isn't
    std::chrono::milliseconds m_slideLimit = kSlideLimit;
    std::chrono::milliseconds m_hiddenLimit = kHiddenLimit;
};

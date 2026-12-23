#pragma once

#include "background/backgroundplayer.h"
#include "output/frametally.h"
#include "output/platformdisplay.h"
#include "video/framewatchdog.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QVideoSink>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

// The switch for the performance statistics (#425). Every output shows them in a corner. They let the
// operator check before a service that the outputs and a background video run smoothly. The
// audience sees them too, so the operator window shows a banner while they're on. They stay on when
// slides go live. The switch is never saved, so it's off at every launch.
class PerformanceStats : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY onChanged)

public:
    using QObject::QObject;

    bool on() const { return m_on; }
    void setOn(bool on);

signals:
    void onChanged();

private:
    bool m_on = false;
};

// Measures the window that draws `picture` and writes the panel's text once a second. The panel
// creates this object, so nothing is connected or counted while the statistics are off.
class OutputMeter : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    // The item that contains everything the output draws. Its size is the output's resolution.
    Q_PROPERTY(QQuickItem *picture MEMBER m_picture REQUIRED)
    Q_PROPERTY(BackgroundPlayer *player MEMBER m_player REQUIRED)
    // Whether the slide's text fades or moves in the picture now. The meter asks the player about the
    // background.
    Q_PROPERTY(bool textChanging READ textChanging WRITE setTextChanging NOTIFY textChangingChanged)
    Q_PROPERTY(QStringList lines READ lines NOTIFY linesChanged)

public:
    // Tests set these, so they don't depend on this Mac's displays or speed.
    struct Backend
    {
        visualis::FrameWatchdog::Clock clock = visualis::FrameWatchdog::steadyClock;
        std::function<bool(const QQuickWindow &)> isExposed = [](const QQuickWindow &w) { return w.isExposed(); };
        std::function<std::optional<quint64>()> videoMemory = videoMemoryInUse;   // in bytes
    };

    explicit OutputMeter(QObject *parent = nullptr);
    OutputMeter(QQuickItem *picture, BackgroundPlayer *player, Backend backend, QObject *parent = nullptr);
    ~OutputMeter() override;

    void classBegin() override {}
    void componentComplete() override;

    bool textChanging() const { return m_textChanging; }
    void setTextChanging(bool changing);
    QStringList lines() const { return m_lines; }
    // The timer calls this once a second.
    void read();

signals:
    void textChangingChanged();
    void linesChanged();

private:
    // Restarts the measurement for the window that draws the picture now and the display it's on.
    void start();
    void stop();
    // Checks what moves in the picture now: an animation, a video or both.
    void followMotion();
    // Counts the frames of the video that `sink` draws from now on. If `sink` is null, it counts none.
    void measureVideo(QVideoSink *sink);
    // The picture's size in the display's own pixels.
    QSize pixels() const;
    void setLines(const QStringList &lines);

    QPointer<QQuickItem> m_picture;
    QPointer<BackgroundPlayer> m_player;
    Backend m_backend;
    QTimer m_timer;
    // The render and decoder threads also keep references to the tallies while they report a frame.
    std::shared_ptr<visualis::FrameTally> m_frames;    // null while nothing is measured
    std::shared_ptr<visualis::VideoTally> m_video;     // null while no video moves in the picture
    QPointer<QVideoSink> m_videoSink;                  // the one m_video counts
    QList<QMetaObject::Connection> m_frameConnections, m_videoConnections;   // that report to them
    bool m_textChanging = false;
    QStringList m_lines;
};

// Returns the panel's text. `video` is empty when the output shows no playing video. `videoMemory` is
// in bytes, and it's empty where the system doesn't report it.
QStringList performanceLines(QSize pixels, double refreshRate, const visualis::FrameTally::Reading &frames,
                             const std::optional<visualis::VideoTally::Reading> &video,
                             std::optional<quint64> videoMemory);

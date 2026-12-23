#pragma once

#include "background/backgroundplayer.h"
#include "output/frametally.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickItem>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QVideoSink>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class QQuickWindow;

// The switch for the performance statistics (#425), which every output shows in a corner, for checking
// before a service that the outputs and a background video run smoothly. The audience sees them too, so
// the operator window has a banner while they're on. They stay on while slides go live. The switch is
// never saved, so it's off at every launch.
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

// Measures the window that draws `picture` and puts the numbers into words for the panel, once a
// second. The panel makes one, so nothing is connected or counted while the statistics are off.
class OutputMeter : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    // Everything the output draws. Its size is the output's resolution.
    Q_PROPERTY(QQuickItem *picture MEMBER m_picture REQUIRED)
    Q_PROPERTY(QStringList lines READ lines NOTIFY linesChanged)

public:
    // Tests set these, so they don't depend on this Mac's displays or speed.
    struct Backend
    {
        std::function<qint64()> clock;   // monotonic nanoseconds, on any thread
        std::function<bool(const QQuickWindow &)> isExposed;
        std::function<std::optional<quint64>()> videoMemory;   // in bytes
        QPointer<BackgroundPlayer> player;
    };

    explicit OutputMeter(QObject *parent = nullptr);
    OutputMeter(QQuickItem *picture, Backend backend, QObject *parent = nullptr);
    ~OutputMeter() override;

    void classBegin() override {}
    void componentComplete() override;

    QStringList lines() const { return m_lines; }
    // The timer calls this once a second.
    void read();

signals:
    void linesChanged();

private:
    // Starts over with a new tally, on the picture's window and the video it shows now.
    void start();
    void stop();
    // The sink of the video that moves in the picture, or null.
    QVideoSink *movingVideo() const;
    // Starts over when the picture shows another video, or when its video starts or stops moving.
    // Returns whether it did.
    bool followVideo();
    // The picture's size in the display's own pixels.
    QSize pixels() const;
    void setLines(const QStringList &lines);

    QPointer<QQuickItem> m_picture;
    Backend m_backend;
    QTimer m_timer;
    // The render and decoder threads hold it too while they report a frame.
    std::shared_ptr<visualis::FrameTally> m_tally;
    QList<QMetaObject::Connection> m_connections;   // that report to m_tally
    QPointer<QVideoSink> m_video;
    bool m_hasVideo = false;
    QStringList m_lines;
};

// The panel's text. `videoMoving` says that the output shows a playing video. `videoMemory` is in bytes.
QStringList performanceLines(QSize pixels, double refreshRate, const visualis::FrameTally::Reading &reading,
                             bool videoMoving, std::optional<quint64> videoMemory);

#include "output/performancestats.h"

#include "output/outputcontroller.h"
#include "output/platformdisplay.h"

#include <QQmlEngine>
#include <QQuickWindow>
#include <QScreen>
#include <QVideoFrame>

#include <algorithm>
#include <chrono>

using namespace visualis;
using namespace std::chrono_literals;

namespace {

qint64 steadyNow()
{
    return std::chrono::nanoseconds(std::chrono::steady_clock::now().time_since_epoch()).count();
}

QString frames(int count)
{
    return QStringLiteral("%1 %2").arg(count).arg(count == 1 ? "frame" : "frames");
}

// 30, 29.97, 59.94: at most two decimals.
QString rate(double hz)
{
    return QString::number(qRound(hz * 100) / 100.0);
}

QString displayLine(QSize pixels, double refreshRate)
{
    const QString size = QStringLiteral("%1 × %2").arg(pixels.width()).arg(pixels.height());
    return refreshRate > 0 ? QStringLiteral("%1 at %2 Hz").arg(size, rate(refreshRate)) : size;
}

} // namespace

QStringList performanceLines(QSize pixels, double refreshRate, const FrameTally::Reading &r, bool videoMoving,
                             std::optional<quint64> videoMemory)
{
    QStringList lines{displayLine(pixels, refreshRate)};
    if (r.frames == 0 && !videoMoving) {
        // Qt draws only when something changes, so this is right for a still slide.
        lines << QStringLiteral("Idle: nothing is changing");
    } else {
        lines << QStringLiteral("%1 drawn in the last second").arg(frames(r.frames));
        if (r.longestGapMs > 0)
            lines << QStringLiteral("Longest gap: %1 ms").arg(qRound(r.longestGapMs));
    }
    if (videoMoving) {
        QString video = r.videoRate > 0 ? QStringLiteral("Video at %1 fps").arg(rate(r.videoRate)) : QStringLiteral("Video");
        video += QStringLiteral(": %1 arrived, %2 drawn").arg(frames(r.videoArrived)).arg(r.videoDrawn);
        if (r.videoArrived > r.videoDrawn)
            video += QStringLiteral(", %1 dropped").arg(r.videoArrived - r.videoDrawn);
        lines << video;
    }
    if (videoMemory)
        lines << QStringLiteral("Video memory: %1 MB for all of Visualis").arg(qRound64(double(*videoMemory) / 1e6));
    return lines;
}

void PerformanceStats::setOn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    qCInfo(lcOutput) << "performance statistics" << (on ? "on" : "off");
    emit onChanged();
}

OutputMeter::OutputMeter(QObject *parent)
    : QObject(parent)
    , m_backend{steadyNow, [](const QQuickWindow &window) { return window.isExposed(); }, videoMemoryInUse}
{
}

OutputMeter::OutputMeter(QQuickItem *picture, Backend backend, QObject *parent)
    : QObject(parent)
    , m_picture(picture)
    , m_backend(std::move(backend))
{
    componentComplete();
}

OutputMeter::~OutputMeter()
{
    stop();
}

void OutputMeter::componentComplete()
{
    if (!m_backend.player) {
        if (QQmlEngine *engine = qmlEngine(this))
            m_backend.player = engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
    }
    connect(m_picture, &QQuickItem::windowChanged, this, &OutputMeter::start);
    if (m_backend.player) {
        for (const auto signal : {&BackgroundPlayer::transportChanged, &BackgroundPlayer::slotsChanged,
                                  &BackgroundPlayer::opacityChanged})
            connect(m_backend.player, signal, this, &OutputMeter::followVideo);
    }
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(1s);
    connect(&m_timer, &QTimer::timeout, this, &OutputMeter::read);
    start();
}

void OutputMeter::start()
{
    stop();
    m_timer.start();   // a full second for the first reading
    QQuickWindow *window = m_picture ? m_picture->window() : nullptr;
    if (!window)
        return;
    m_tally = std::make_shared<FrameTally>(m_backend.clock());
    m_tally->setRefreshRate(window->screen()->refreshRate());
    if (m_lines.isEmpty())
        setLines({displayLine(pixels(), window->screen()->refreshRate()), QStringLiteral("Measuring…")});

    // These run on the render thread and the decoder thread, so they only use the tally. They hold it
    // themselves, because a frame may still be reporting to it after this object has let go.
    const auto tally = m_tally;
    m_connections = {
        connect(window, &QQuickWindow::beforeSynchronizing, this, [tally] { tally->syncStarting(); }, Qt::DirectConnection),
        connect(window, &QQuickWindow::afterSynchronizing, this, [tally] { tally->synced(); }, Qt::DirectConnection),
        connect(window, &QQuickWindow::frameSwapped, this,
                [tally, now = m_backend.clock] { tally->frameShown(now()); }, Qt::DirectConnection),
        connect(window, &QWindow::screenChanged, this, &OutputMeter::start),
    };
    m_video = movingVideo();
    m_hasVideo = m_video;
    m_tally->setVideoMoving(m_hasVideo);
    if (m_video) {
        m_connections << connect(m_video, &QVideoSink::videoFrameChanged, this, [tally](const QVideoFrame &frame) {
            if (frame.isValid())
                tally->videoFrameArrived(frame.endTime() - frame.startTime());
        }, Qt::DirectConnection);
    }
}

void OutputMeter::stop()
{
    for (const QMetaObject::Connection &c : std::as_const(m_connections))
        disconnect(c);
    m_connections.clear();
    m_tally.reset();
}

QVideoSink *OutputMeter::movingVideo() const
{
    if (!m_backend.player || !m_backend.player->videoMoving())
        return nullptr;
    const QList<QVideoSink *> sinks = m_backend.player->frontSinks();
    const auto it = std::find_if(sinks.cbegin(), sinks.cend(), [this](const QVideoSink *sink) {
        const auto *view = qobject_cast<QQuickItem *>(sink->parent());   // its VideoOutput
        return view && view->isVisible() && m_picture->isAncestorOf(view);
    });
    return it == sinks.cend() ? nullptr : *it;
}

bool OutputMeter::followVideo()
{
    if (!m_tally || !m_picture)
        return false;
    const QVideoSink *video = movingVideo();
    if (video == m_video && bool(video) == m_hasVideo)
        return false;
    start();
    return true;
}

void OutputMeter::read()
{
    QQuickWindow *window = m_picture ? m_picture->window() : nullptr;
    // macOS stops drawing a window that's covered or on a sleeping display. That isn't a gap.
    if (!window || !m_backend.isExposed(*window)) {
        stop();
        return;
    }
    if (!m_tally) {
        start();
        return;
    }
    if (followVideo())
        return;
    const double refreshRate = window->screen()->refreshRate();
    m_tally->setRefreshRate(refreshRate);
    setLines(performanceLines(pixels(), refreshRate, m_tally->take(m_backend.clock()), m_hasVideo,
                              m_backend.videoMemory()));
}

QSize OutputMeter::pixels() const
{
    return (m_picture->size() * m_picture->window()->effectiveDevicePixelRatio()).toSize();
}

void OutputMeter::setLines(const QStringList &lines)
{
    if (lines == m_lines)
        return;
    m_lines = lines;
    if (m_tally)
        m_tally->expectOwnRedraw();
    emit linesChanged();
}

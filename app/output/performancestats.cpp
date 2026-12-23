#include "output/performancestats.h"

#include "output/outputcontroller.h"

#include <QScreen>
#include <QVideoFrame>

#include <chrono>

using namespace visualis;
using namespace std::chrono_literals;

namespace {

QString frameCount(int count)
{
    return QStringLiteral("%1 %2").arg(count).arg(count == 1 ? "frame" : "frames");
}

// Shows at most two decimals, for example: 30, 29.97, 59.94.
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

QStringList performanceLines(QSize pixels, double refreshRate, const FrameTally::Reading &frames,
                             const std::optional<VideoTally::Reading> &video, std::optional<quint64> videoMemory)
{
    QStringList lines{displayLine(pixels, refreshRate)};
    if (frames.frames == 0 && frames.longestGapMs == 0 && !video) {
        // Qt draws only when something changes, so this is correct for a still slide.
        lines << QStringLiteral("Idle: nothing is changing");
    } else {
        lines << QStringLiteral("%1 drawn in the last second").arg(frameCount(frames.frames));
        if (frames.longestGapMs > 0)
            lines << QStringLiteral("Longest gap: %1 ms").arg(qRound(frames.longestGapMs));
    }
    if (video) {
        QString line = video->rate > 0 ? QStringLiteral("Video at %1 fps").arg(rate(video->rate)) : QStringLiteral("Video");
        line += QStringLiteral(": %1 arrived, %2 drawn").arg(frameCount(video->arrived)).arg(video->drawn);
        if (video->arrived > video->drawn)
            line += QStringLiteral(", %1 dropped").arg(video->arrived - video->drawn);
        lines << line;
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

OutputMeter::OutputMeter(QObject *parent) : QObject(parent) {}

OutputMeter::OutputMeter(QQuickItem *picture, BackgroundPlayer *player, Backend backend, QObject *parent)
    : QObject(parent)
    , m_picture(picture)
    , m_player(player)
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
    connect(m_picture, &QQuickItem::windowChanged, this, &OutputMeter::start);
    for (const auto signal : {&BackgroundPlayer::motionChanged, &BackgroundPlayer::transportChanged,
                              &BackgroundPlayer::slotsChanged, &BackgroundPlayer::opacityChanged})
        connect(m_player, signal, this, &OutputMeter::followMotion);
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(1s);
    connect(&m_timer, &QTimer::timeout, this, &OutputMeter::read);
    start();
}

void OutputMeter::setTextChanging(bool changing)
{
    if (changing == m_textChanging)
        return;
    m_textChanging = changing;
    followMotion();
    emit textChangingChanged();
}

void OutputMeter::start()
{
    stop();
    m_timer.start();   // a full second for the first reading
    QQuickWindow *window = m_picture ? m_picture->window() : nullptr;
    if (!window)
        return;
    m_frames = std::make_shared<FrameTally>(m_backend.clock());
    if (m_lines.isEmpty())
        setLines({displayLine(pixels(), window->screen()->refreshRate()), QStringLiteral("Measuring…")});

    // These run on the render thread, and measureVideo()'s also run on the decoder thread, so they use
    // only the tallies. Each one keeps its own reference to them, because a frame may still be
    // reporting after this object releases them.
    const auto frames = m_frames;
    m_frameConnections = {
        connect(window, &QQuickWindow::afterSynchronizing, this, [frames] { frames->synced(); }, Qt::DirectConnection),
        connect(window, &QQuickWindow::frameSwapped, this,
                [frames, now = m_backend.clock] { frames->frameShown(now()); }, Qt::DirectConnection),
        connect(window, &QWindow::screenChanged, this, &OutputMeter::start),
    };
    followMotion();
}

void OutputMeter::stop()
{
    measureVideo(nullptr);
    for (const QMetaObject::Connection &c : std::as_const(m_frameConnections))
        disconnect(c);
    m_frameConnections.clear();
    m_frames.reset();
}

void OutputMeter::followMotion()
{
    if (!m_frames || !m_picture)
        return;
    m_frames->setAnimating(m_textChanging || (m_player && m_player->animatesIn(m_picture)), m_backend.clock());
    QVideoSink *sink = m_player ? m_player->movingVideoIn(m_picture) : nullptr;
    if (sink != m_videoSink || bool(sink) != bool(m_video))
        measureVideo(sink);
}

void OutputMeter::measureVideo(QVideoSink *sink)
{
    const qint64 now = m_backend.clock();
    for (const QMetaObject::Connection &c : std::as_const(m_videoConnections))
        disconnect(c);
    m_videoConnections.clear();
    if (m_video)
        m_frames->addGap(m_video->takeLongestGap(now));   // for the next reading
    m_video.reset();
    m_videoSink = sink;
    if (!sink)
        return;
    m_video = std::make_shared<VideoTally>(now);
    QQuickWindow *window = m_picture->window();
    const auto frames = m_frames;
    const auto video = m_video;
    m_videoConnections = {
        connect(window, &QQuickWindow::beforeSynchronizing, this, [video] { video->syncStarting(); }, Qt::DirectConnection),
        connect(window, &QQuickWindow::afterSynchronizing, this, [frames, video] {
            if (video->synced())
                frames->drawsNewVideo();
        }, Qt::DirectConnection),
        connect(window, &QQuickWindow::frameSwapped, this,
                [video, now = m_backend.clock] { video->frameShown(now()); }, Qt::DirectConnection),
        connect(sink, &QVideoSink::videoFrameChanged, this, [video](const QVideoFrame &frame) {
            if (frame.isValid())
                video->frameArrived(frame.endTime() - frame.startTime());
        }, Qt::DirectConnection),
    };
}

void OutputMeter::read()
{
    QQuickWindow *window = m_picture ? m_picture->window() : nullptr;
    // macOS stops drawing a window that's covered or on a sleeping display. That isn't a gap.
    if (!window || !m_backend.isExposed(*window)) {
        stop();
        return;
    }
    if (!m_frames) {
        start();
        return;
    }
    const qint64 now = m_backend.clock();
    if (m_video)
        m_frames->addGap(m_video->takeLongestGap(now));
    const FrameTally::Reading frames = m_frames->take(now);
    setLines(performanceLines(pixels(), window->screen()->refreshRate(), frames,
                              m_video ? m_video->take(now) : std::nullopt, m_backend.videoMemory()));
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
    if (m_frames)
        m_frames->expectOwnRedraw();
    emit linesChanged();
}

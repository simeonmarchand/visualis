#include "video/videoengine.h"

#include <QAudioOutput>
#include <QMutexLocker>
#include <QTimer>
#include <QVideoFrame>
#include <rhi/qrhi.h>

#include <algorithm>

using namespace visualis;
using namespace std::chrono;

Q_LOGGING_CATEGORY(lcVideo, "visualis.video")
Q_LOGGING_CATEGORY(lcVideoFrames, "visualis.video.frames", QtInfoMsg)

VideoEngine::VideoEngine(QObject *parent)
    : VideoEngine(Backend{}, parent)
{
}

VideoEngine::VideoEngine(Backend backend, QObject *parent)
    : QObject(parent)
    , m_makePlayer(std::move(backend.makePlayer))
    , m_watchdog(FrameWatchdog::Timing{}, std::move(backend.clock))
    , m_status(QStringLiteral("No background"))
{
    m_clock.start();
    connect(&m_watchdog, &FrameWatchdog::playing, this, [this] {
        m_failuresInARow = 0;
        setStatus(QStringLiteral("Playing"), m_alert);
        emit playing();
    });
    connect(&m_watchdog, &FrameWatchdog::stalled, this, &VideoEngine::onStalled);
    if (backend.followsDisplaySleep) {
        m_sleepWatcher = std::make_unique<DisplaySleepWatcher>();
        m_displaysAsleep = m_sleepWatcher->displaysAsleep();
        connect(m_sleepWatcher.get(), &DisplaySleepWatcher::displaysAsleepChanged, this,
                &VideoEngine::setDisplaysAsleep);
    }
    m_audioDevice = QMediaDevices::defaultAudioOutput();
    connect(&m_devices, &QMediaDevices::audioOutputsChanged, this,
            [this] { setAudioDevice(QMediaDevices::defaultAudioOutput()); });
}

VideoEngine::~VideoEngine()
{
    // Stopping the player emits a signal. The engine's owner may be partway through its own
    // destruction, so it must not receive that signal.
    const QSignalBlocker quiet(this);
    // The player is a child, which QObject would delete after the hub and its GPU context.
    stopPlayer();
    // The held frame may be a texture of the hub's GPU context, which is destroyed before it.
    QMutexLocker lock(&m_targetsMutex);
    m_lastFrame = {};
}

void VideoEngine::addTarget(QVideoSink *sink)
{
    if (!sink)
        return;
    {
        QMutexLocker lock(&m_targetsMutex);
        m_targets.push_back(sink);
        if (m_lastFrame.isValid())
            sink->setVideoFrame(m_lastFrame);
    }
    connect(sink, &QObject::destroyed, this, [this, sink] {
        QMutexLocker lock(&m_targetsMutex);
        std::erase(m_targets, sink);
    }, Qt::DirectConnection);
    if (!m_player)
        startPlayer();
}

void VideoEngine::removeTarget(QVideoSink *sink)
{
    QMutexLocker lock(&m_targetsMutex);
    std::erase(m_targets, sink);
}

void VideoEngine::setSource(const QUrl &source)
{
    if (source == m_source)
        return;
    m_source = source;
    m_paused = false;   // a new background plays
    qCInfo(lcVideo).noquote() << "background" << (source.isEmpty() ? QStringLiteral("none") : source.toString());
    m_failuresInARow = 0;
    m_alert.clear();
    stopPlayer();
    {
        QMutexLocker lock(&m_targetsMutex);
        m_lastFrame = {};
        for (QVideoSink *sink : m_targets)
            sink->setVideoFrame(QVideoFrame());   // drop the old picture
    }
    startPlayer();
    emit sourceChanged();
}

// The hub's own GPU context, so decoding doesn't depend on any output window being alive
// (an output's context dies with its window on hot-plug). Without one, frames arrive in
// CPU memory: about 2x the CPU and 2.5x the memory at 4K (P1). On Metal the outputs draw
// the hub's textures because they share the one MTLDevice.
QRhi *VideoEngine::hubRhi()
{
#ifdef Q_OS_APPLE
    if (!m_hubRhi && !m_hubRhiFailed) {
        QRhiMetalInitParams params;
        m_hubRhi.reset(QRhi::create(QRhi::Metal, &params));
        m_hubRhiFailed = !m_hubRhi;
        if (m_hubRhiFailed)
            qCWarning(lcVideo) << "no Metal context for the video hub; decoding to CPU memory";
    }
#endif
    return m_hubRhi.get();
}

void VideoEngine::startPlayer()
{
    ++m_generation;
    bool hasTargets;
    {
        QMutexLocker lock(&m_targetsMutex);
        hasTargets = !m_targets.empty();
    }
    if (m_source.isEmpty() || !hasTargets) {
        setStatus(QStringLiteral("No background"), {});
        return;
    }

    m_hub = std::make_unique<QVideoSink>();
    m_hub->setRhi(hubRhi());
    // Fan out on the decoder's thread: VideoOutput sinks take frames from any thread.
    connect(m_hub.get(), &QVideoSink::videoFrameChanged, this, &VideoEngine::onFrame, Qt::DirectConnection);

    m_player = m_makePlayer(this);
    connect(m_player, &VideoPlayer::errorOccurred, this, [this](const QString &message) {
        // The watchdog notices the missing frames and retries, backing off.
        qCWarning(lcVideo).noquote() << "player error:" << message;
        setStatus(QStringLiteral("Can't play: %1").arg(message), QStringLiteral("Background video can't play: %1").arg(message));
    });
    connect(m_player, &VideoPlayer::positionChanged, this, &VideoEngine::positionChanged);
    connect(m_player, &VideoPlayer::durationChanged, this, &VideoEngine::transportChanged);
    connect(m_player, &VideoPlayer::ended, this, &VideoEngine::onEnded);
    m_player->setLooping(!m_playOnce);
    m_player->setVideoSink(m_hub.get());
    applyAudio();
    m_player->setSource(m_source);
    m_loggedFirstFrame = false;
    m_lastStartUs = -1;
    // If the engine was paused while a restart was pending, the new player starts from the
    // beginning and pauses on its first frame.
    applyPlayState();
    emit transportChanged();
}

void VideoEngine::applyPlayState()
{
    if (m_ended) {
        // Pausing at the end changes nothing on screen. The last frame stays, and the status stays
        // "Ended". Calling pause() here may show the first frame instead.
        if (m_paused)
            return;
        m_ended = false;
        m_player->setPosition(0);   // Play starts it over
    }
    if (m_paused) {
        m_watchdog.stop();   // no frames now is on purpose
        m_player->pause();
        setStatus(QStringLiteral("Paused"), m_alert);
        return;
    }
    m_player->play();
    m_watchdog.start();   // says "Playing" at the first frame
    if (m_failuresInARow == 0)
        setStatus(QStringLiteral("Loading"), m_alert);
}

void VideoEngine::stopPlayer()
{
    ++m_generation;
    m_watchdog.stop();
    if (m_player) {
        m_player->stop();
        delete m_player;   // before the hub it renders into
        m_player = nullptr;
        m_ended = false;
        emit transportChanged();
    }
    m_hub.reset();
}

void VideoEngine::onFrame(const QVideoFrame &frame)
{
    if (!frame.isValid())
        return;
    const qint64 durationUs = frame.endTime() - frame.startTime();
    m_watchdog.frameArrived(microseconds(durationUs > 0 ? durationUs : 0));
    {
        QMutexLocker lock(&m_targetsMutex);
        m_lastFrame = frame;
        for (QVideoSink *sink : m_targets)
            sink->setVideoFrame(frame);
    }

    if (!lcVideoFrames().isDebugEnabled())
        return;
    const qint64 now = m_clock.nsecsElapsed();
    if (!m_loggedFirstFrame) {
        // Whether frames stay on the GPU (rhi-texture) or come through CPU memory.
        m_loggedFirstFrame = true;
        m_secondStartNs = now;
        m_framesThisSecond = 0;
        qCDebug(lcVideoFrames).noquote()
            << "first frame:" << (frame.handleType() == QVideoFrame::RhiTextureHandle ? "rhi-texture" : "cpu-memory")
            << QVideoFrameFormat::pixelFormatToString(frame.pixelFormat()) << frame.size();
    }
    ++m_framesThisSecond;
    if (now - m_secondStartNs >= 1'000'000'000) {
        qCDebug(lcVideoFrames).noquote() << "decoded" << m_framesThisSecond << "frames in the last second";
        m_secondStartNs = now;
        m_framesThisSecond = 0;
    }
    // The loop point: presentation time jumps back. The gap is the wall time between the
    // last frame and the first of the next loop, beyond one frame's duration.
    const qint64 startUs = frame.startTime();
    if (m_lastStartUs >= 0 && startUs >= 0 && startUs + 500'000 < m_lastStartUs) {
        const double wallMs = (now - m_lastFrameNs) / 1e6;
        qCDebug(lcVideoFrames).noquote() << QStringLiteral("loop: %1 ms between frames, gap %2 ms")
                                                .arg(wallMs, 0, 'f', 1).arg(wallMs - durationUs / 1000.0, 0, 'f', 1);
    }
    m_lastStartUs = startUs;
    m_lastFrameNs = now;
}

void VideoEngine::setPaused(bool paused)
{
    // An ended video that was never paused (it ended after the layer moved on, and was picked
    // again) still starts over when asked to play.
    if (paused == m_paused && !(m_ended && !paused))
        return;
    m_paused = paused;
    qCInfo(lcVideo) << (paused ? "paused" : "resumed");
    // When there is no player, because a restart is pending or there is nothing to play,
    // startPlayer() applies the paused state.
    if (m_player)
        applyPlayState();
    emit transportChanged();
}

qint64 VideoEngine::position() const
{
    return m_player ? m_player->position() : 0;
}

qint64 VideoEngine::duration() const
{
    return m_player ? m_player->duration() : 0;
}

void VideoEngine::seek(qint64 ms)
{
    if (!m_player)
        return;
    m_player->setPosition(ms);
    if (m_ended) {
        // After a scrub back from the end, the player shows the frame at the new position, like any
        // paused video.
        m_ended = false;
        applyPlayState();
        emit transportChanged();
    }
}

void VideoEngine::setPlayOnce(bool playOnce)
{
    if (playOnce == m_playOnce)
        return;
    m_playOnce = playOnce;
    qCInfo(lcVideo) << (playOnce ? "plays once" : "loops");
    if (m_player)
        m_player->setLooping(!playOnce);
}

void VideoEngine::onEnded()
{
    // A looping video only ends if it can't loop (Qt loops only a seekable source). It stays the
    // watchdog's, which restarts it and tells the operator, as before #495.
    if (!m_playOnce)
        return;
    // The outputs keep the last frame, because onFrame skips the empty frame.
    m_ended = true;
    m_watchdog.stop();   // no frames now is on purpose
    setStatus(QStringLiteral("Ended"), m_alert);
    emit transportChanged();
    emit ended();
}

void VideoEngine::setVolume(float volume)
{
    volume = std::clamp(volume, 0.0f, 1.0f);
    if (volume == m_volume)
        return;
    m_volume = volume;
    applyAudio();
}

void VideoEngine::setAudioDevice(const QAudioDevice &device)
{
    if (device == m_audioDevice)
        return;
    m_audioDevice = device;
    qCInfo(lcVideo).noquote() << "audio output:" << (device.isNull() ? QStringLiteral("none") : device.description());
    applyAudio();   // the player plays on
}

void VideoEngine::applyAudio()
{
    if (m_audioDevice.isNull() || (!m_audio && m_volume == 0)) {
        if (m_player)
            m_player->setAudioOutput(nullptr);
        return;
    }
    if (!m_audio)
        m_audio = new QAudioOutput(this);
    m_audio->setDevice(m_audioDevice);
    m_audio->setVolume(m_volume);
    if (m_player && m_player->audioOutput() != m_audio)
        m_player->setAudioOutput(m_audio);
}

void VideoEngine::setDisplaysAsleep(bool asleep)
{
    if (asleep == m_displaysAsleep)
        return;
    m_displaysAsleep = asleep;
    qCInfo(lcVideo) << (asleep ? "displays asleep" : "displays awake");
    if (asleep)
        return;
    // Don't wait out a backoff timer: whatever stalled while asleep wasn't the file's fault.
    // Restarting also covers a player that stopped without the watchdog noticing yet.
    m_failuresInARow = 0;
    // A paused or ended player's frame is still on the outputs, so keep its position.
    if (!m_source.isEmpty() && !(m_player && (m_paused || m_ended))) {
        stopPlayer();
        startPlayer();
    }
}

void VideoEngine::onStalled(milliseconds silence)
{
    if (m_displaysAsleep) {
        // Expected: no frames while every display sleeps. Wake restarts the player.
        qCInfo(lcVideo).noquote() << QStringLiteral("no frames for %1 ms while the displays sleep; waiting for wake")
                                         .arg(silence.count());
        stopPlayer();
        setStatus(QStringLiteral("Paused while the displays sleep"), m_alert);
        return;
    }
    ++m_failuresInARow;
    ++m_restartCount;
    const milliseconds delay = restartDelay(m_failuresInARow);
    qCWarning(lcVideo).noquote() << QStringLiteral("no frames for %1 ms; restarting the player in %2 ms (restart %3)")
                                        .arg(silence.count()).arg(delay.count()).arg(m_restartCount);
    setStatus(QStringLiteral("Restarting"),
              QStringLiteral("Background video stopped for %1 s and was restarted (%2 %3).")
                  .arg(silence.count() / 1000.0, 0, 'f', 1).arg(m_restartCount)
                  .arg(m_restartCount == 1 ? "time" : "times"));
    // Outputs keep the last frame meanwhile, which looks better than black.
    stopPlayer();
    const int generation = m_generation;
    QTimer::singleShot(delay, this, [this, generation] {
        if (generation == m_generation)
            startPlayer();
    });
}

void VideoEngine::setStatus(const QString &status, const QString &alert)
{
    if (status == m_status && alert == m_alert)
        return;
    m_status = status;
    m_alert = alert;
    qCInfo(lcVideo).noquote() << "status:" << status;
    emit statusChanged();
}

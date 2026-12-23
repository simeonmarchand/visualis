#pragma once

#include "output/platformdisplay.h"
#include "video/framewatchdog.h"
#include "video/videoplayer.h"

#include <QAudioDevice>
#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QMediaDevices>
#include <QMutex>
#include <QObject>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>

#include <functional>
#include <memory>
#include <vector>

class QAudioOutput;
class QRhi;

Q_DECLARE_LOGGING_CATEGORY(lcVideo)
// Frame and loop-gap measurements, off unless enabled:
//   QT_LOGGING_RULES="visualis.video.frames.debug=true"
Q_DECLARE_LOGGING_CATEGORY(lcVideoFrames)

// Plays the background video, looping or once (#495), on every output that shows it, and plays its
// sound at the volume the background player sets (#506). Per ADR 0001, one decoder feeds a hub sink
// that has its own GPU context, and the hub sink passes each frame to every output's sink. Frame
// copies share the GPU texture, so the outputs always show the same frame and nothing is copied.
// Slide changes never touch the video engine (plan 5.6).
//
// A watchdog restarts the player if frames stop arriving and tells the operator. While
// every display is asleep AVFoundation delivers no frames at all, so stalls then aren't
// failures, and the player restarts the moment the displays wake (#61).
//
// The background player owns one per slot (backgroundsource.h); nothing else sets its source.
class VideoEngine : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    // Status text for the operator. It is "No background", "Loading", "Playing", "Paused", "Ended",
    // or a description of the error.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // A problem the operator should know about, e.g. a restart after a stall; empty when fine.
    Q_PROPERTY(QString alert READ alert NOTIFY statusChanged)
    Q_PROPERTY(int restartCount READ restartCount NOTIFY statusChanged)

public:
    // The player the engine plays through, the clock it keeps time with, and the source of the
    // displays' state. The defaults are the app's. Tests swap in a fake player and clock and set the
    // display state themselves, so they don't depend on this Mac's displays or load (#459).
    struct Backend
    {
        std::function<VideoPlayer *(QObject *parent)> makePlayer = [](QObject *parent) {
            return new QtVideoPlayer(parent);
        };
        visualis::FrameWatchdog::Clock clock = visualis::FrameWatchdog::steadyClock;
        // When false, the displays count as awake until setDisplaysAsleep says otherwise.
        bool followsDisplaySleep = true;
    };

    explicit VideoEngine(QObject *parent = nullptr);
    explicit VideoEngine(Backend backend, QObject *parent = nullptr);
    ~VideoEngine() override;

    // An output's VideoOutput.videoSink. It gets the last frame at once, so a view added while the
    // video is paused isn't black. Targets that are destroyed drop out on their own.
    Q_INVOKABLE void addTarget(QVideoSink *sink);
    // Takes `sink` out before it's destroyed. Dropping out on destruction comes too late for a
    // sink destroyed while video plays: by QObject::destroyed, QVideoSink's own destructor has
    // run, and the decoder thread could still deliver to it.
    void removeTarget(QVideoSink *sink);

    QUrl source() const { return m_source; }
    void setSource(const QUrl &source);
    QString status() const { return m_status; }
    QString alert() const { return m_alert; }
    int restartCount() const { return m_restartCount; }

    // The transport (#361), in milliseconds.
    bool paused() const { return m_paused; }
    // Played once to its end, holding the last frame until Play starts it over.
    bool hasEnded() const { return m_ended; }
    // Holds the current frame on the outputs. The watchdog doesn't count a pause as a stall. A new
    // source starts playing.
    void setPaused(bool paused);
    qint64 position() const;
    qint64 duration() const;
    void seek(qint64 ms);
    // Plays the video once and holds its last frame instead of looping (#495). Takes effect on the
    // playing video at once.
    void setPlayOnce(bool playOnce);

    // How loud the video's audio track plays (#506), linear from 0 to 1. At 0, the default, the player
    // has no audio output until the video is first heard, so a muted video plays as before. A change
    // takes effect on the playing video at once.
    void setVolume(float volume);
    // Follows the system's default audio output. It is public so tests can simulate a device change.
    // With no device, the video plays silently. A change never restarts the player.
    void setAudioDevice(const QAudioDevice &device);

    // Follows DisplaySleepWatcher unless the backend says not to. It is public so tests can simulate
    // sleep and wake.
    void setDisplaysAsleep(bool asleep);

signals:
    void sourceChanged();
    void statusChanged();
    // Emitted when the paused state, the ended state or the duration changes.
    void transportChanged();
    void positionChanged();
    // The first frame after a start, or a restart, arrived.
    void playing();
    // Emitted when a video set to play once reaches its end. Its last frame stays on the outputs.
    void ended();

private:
    QRhi *hubRhi();
    void startPlayer();
    void stopPlayer();
    // Plays or pauses the player to match m_paused, then updates the watchdog and status. Playing
    // an ended video starts it from the beginning.
    void applyPlayState();
    // The only place that decides the player's audio output. It makes the output the first time the
    // volume is above 0, then keeps it at m_volume on m_audioDevice. It detaches the output while
    // there is no device.
    void applyAudio();
    void onEnded();
    void onFrame(const QVideoFrame &frame);   // decoder thread
    void onStalled(std::chrono::milliseconds silence);
    void setStatus(const QString &status, const QString &alert);

    // Read on the decoder thread for every frame, so guarded. A view that goes away mid-service,
    // such as a stage picture box, removes its sink with removeTarget before destroying it.
    QMutex m_targetsMutex;
    std::vector<QVideoSink *> m_targets;
    QVideoFrame m_lastFrame;   // for a target added later; guarded by m_targetsMutex too
    // Outlives every player the engine deletes, because the destructor deletes the player first.
    // QtVideoPlayer deletes its inner Qt player later (#548). Once detached from the hub, that Qt
    // player never uses this context again.
    std::unique_ptr<QRhi> m_hubRhi;
    bool m_hubRhiFailed = false;
    std::unique_ptr<QVideoSink> m_hub;
    const std::function<VideoPlayer *(QObject *parent)> m_makePlayer;
    VideoPlayer *m_player = nullptr;   // a child
    // The engine makes it the first time the video is to be heard, and keeps it for the next players.
    QAudioOutput *m_audio = nullptr;
    QAudioDevice m_audioDevice;
    QMediaDevices m_devices;
    float m_volume = 0;
    visualis::FrameWatchdog m_watchdog;
    std::unique_ptr<DisplaySleepWatcher> m_sleepWatcher;   // none when the backend doesn't follow it
    bool m_displaysAsleep = false;
    QUrl m_source;
    QString m_status;
    QString m_alert;
    int m_restartCount = 0;
    bool m_paused = false;
    bool m_playOnce = false;
    bool m_ended = false;   // the player played once to its end and holds the last frame
    int m_failuresInARow = 0;
    int m_generation = 0;   // a newer start cancels a pending delayed restart

    // Frame logging (decoder thread only).
    QElapsedTimer m_clock;   // wall time for the frame log only; the watchdog uses the backend's
    qint64 m_lastStartUs = -1;
    qint64 m_lastFrameNs = 0;
    qint64 m_secondStartNs = 0;
    int m_framesThisSecond = 0;
    bool m_loggedFirstFrame = false;
};

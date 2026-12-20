#pragma once

#include <QObject>
#include <QUrl>

class QAudioOutput;
class QMediaPlayer;
class QVideoSink;

// The player VideoEngine drives. The engine creates one per start and disposes of it on stop. The
// app's player is QtVideoPlayer. The tests drive the engine with FakePlayer, so they don't depend
// on this Mac's displays being awake or on how fast this Mac decodes (#459).
class VideoPlayer : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void setSource(const QUrl &source) = 0;
    // Frames go here, on the decoder's thread.
    virtual void setVideoSink(QVideoSink *sink) = 0;
    // nullptr plays no sound.
    virtual void setAudioOutput(QAudioOutput *output) = 0;
    virtual QAudioOutput *audioOutput() const = 0;
    // Takes effect on the pass in progress.
    virtual void setLooping(bool looping) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void stop() = 0;
    // Milliseconds.
    virtual void setPosition(qint64 ms) = 0;
    virtual qint64 position() const = 0;
    virtual qint64 duration() const = 0;
    // Stops the player and lets go of its source, sink and audio output at once, then destroys it.
    // The caller must not use it again.
    virtual void dispose() { delete this; }

signals:
    void errorOccurred(const QString &message);
    void positionChanged(qint64 ms);
    void durationChanged(qint64 ms);
    // A pass that doesn't loop played to its end.
    void ended();
};

// Qt's media player, which uses AVFoundation on macOS (ADR 0001).
class QtVideoPlayer : public VideoPlayer
{
    Q_OBJECT

public:
    explicit QtVideoPlayer(QObject *parent = nullptr);

    void setSource(const QUrl &source) override;
    void setVideoSink(QVideoSink *sink) override;
    void setAudioOutput(QAudioOutput *output) override;
    QAudioOutput *audioOutput() const override;
    void setLooping(bool looping) override;
    void play() override;
    void pause() override;
    void stop() override;
    void setPosition(qint64 ms) override;
    qint64 position() const override;
    qint64 duration() const override;
    // Destroys the player only after its decoder has finished. Destroying it at once could deadlock
    // AVFoundation with the GUI thread (#548).
    void dispose() override;

private:
    QMediaPlayer *m_player;   // a child
};

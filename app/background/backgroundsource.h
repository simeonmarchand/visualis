#pragma once

#include "video/videoengine.h"

#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>

#include <atomic>
#include <memory>

class QVideoSink;

// Plays one slot of the background player, either a video or a still image. GLOSSARY.md defines
// "Background player". The player has a video source and a still source for each of its two slots,
// and tests swap in fakes.
class BackgroundSource : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // Starts on `path`: opening and playing a video, or decoding a still. ready() once its
    // first picture can be shown, or failed() if it never will. A load replaces the one before.
    virtual void load(const QString &path) = 0;
    // Stops playing or decoding and lets go of the picture.
    virtual void stop() = 0;

    // A video's output sinks; stills ignore them.
    virtual void addTarget(QVideoSink *) {}
    virtual void removeTarget(QVideoSink *) {}
    // A still's picture, empty until ready(); videos have none.
    virtual QImage image() const { return {}; }
    // For the operator, as VideoEngine's: what it's doing, and what went wrong.
    virtual QString status() const { return {}; }
    virtual QString alert() const { return {}; }

    // A video's transport (#361), in milliseconds. A still has no transport and ignores these calls.
    virtual bool paused() const { return false; }
    // Whether a video set to play once has reached its end and is holding its last frame.
    virtual bool hasEnded() const { return false; }
    virtual void setPaused(bool) {}
    virtual qint64 position() const { return 0; }
    virtual qint64 duration() const { return 0; }
    virtual void seek(qint64) {}
    // When set, the video plays once and holds its last frame instead of looping (#495).
    virtual void setPlayOnce(bool) {}
    // How loud a video's audio track plays (#506), linear from 0 to 1, where 0 is silent.
    virtual void setVolume(double) {}

signals:
    void ready();
    void failed(const QString &why);
    void statusChanged();
    // Emitted when the paused state, the ended state or the duration changes.
    void transportChanged();
    void positionChanged();
    // Emitted when a video set to play once reaches its end.
    void ended();
};

// Plays a video, looping or once, through its own VideoEngine. ADR 0001 gives each background one
// decoder. The source is ready when its first frame arrives, so a cut or a fade never shows a blank
// frame between backgrounds. A video that never delivers a first frame stays loading. That happens
// when no output shows it or the file won't play, and VideoEngine's watchdog alert gives the
// reason.
class VideoSource : public BackgroundSource
{
    Q_OBJECT

public:
    explicit VideoSource(QObject *parent = nullptr);
    // Tests pass a fake backend (#459).
    explicit VideoSource(VideoEngine::Backend backend, QObject *parent = nullptr);

    void load(const QString &path) override;
    void stop() override;
    void addTarget(QVideoSink *sink) override { m_engine.addTarget(sink); }
    void removeTarget(QVideoSink *sink) override { m_engine.removeTarget(sink); }
    QString status() const override { return m_engine.status(); }
    QString alert() const override { return m_engine.alert(); }
    // A video that played once to its end shows Play, like a paused one (#495).
    bool paused() const override { return m_engine.paused() || m_engine.hasEnded(); }
    bool hasEnded() const override { return m_engine.hasEnded(); }
    void setPaused(bool paused) override { m_engine.setPaused(paused); }
    qint64 position() const override { return m_engine.position(); }
    qint64 duration() const override { return m_engine.duration(); }
    void seek(qint64 ms) override { m_engine.seek(ms); }
    void setPlayOnce(bool playOnce) override { m_engine.setPlayOnce(playOnce); }
    void setVolume(double volume) override { m_engine.setVolume(float(volume)); }

private:
    VideoEngine m_engine;
    bool m_loading = false;
};

struct StillImage {
    QImage image;
    QString error;   // for the operator; empty when it decoded
};

// Decodes `path` just large enough to cover `bound` (the output, in pixels), turned as its EXIF
// orientation says: never larger than the image, than 8192 a side, or than four times the
// output's pixels. A JPEG decodes at that size directly, so a 50-megapixel photo never sits in
// memory whole; formats that can't scale while decoding are read whole, up to
// medialimits::kImageAllocationMb, then scaled. Any thread.
StillImage decodeStill(const QString &path, const QSize &bound);

// A still image, decoded on the thread pool so a large photo never holds up the outputs.
class StillSource : public BackgroundSource
{
    Q_OBJECT

public:
    explicit StillSource(QObject *parent = nullptr);

    void load(const QString &path) override;
    void stop() override;
    QImage image() const override { return m_image; }
    QString status() const override { return QStringLiteral("Showing a still"); }

    // The size stills decode at: the largest screen, in pixels, as output windows fill their
    // display.
    static QSize outputSize();

private:
    QImage m_image;
    // A newer load or a stop makes an older decode stale; shared with the decoding thread.
    std::shared_ptr<std::atomic<quint64>> m_generation = std::make_shared<std::atomic<quint64>>(0);
};

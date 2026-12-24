#pragma once

#include "background/backgroundsource.h"
#include "media/mediaasset.h"

#include <QImage>
#include <QList>
#include <QVideoSink>

#include <utility>

// Replaces a video or still adapter in tests. It records what the player asks of it, and becomes
// ready or fails only when the test says so.
class FakeSource : public BackgroundSource
{
public:
    explicit FakeSource(visualis::MediaAsset::Kind kind) : kind(kind) {}

    void load(const QString &p) override
    {
        path = p;
        running = true;
        ++loads;
    }
    void stop() override
    {
        running = false;
        path.clear();
    }
    QImage image() const override { return running && kind == visualis::MediaAsset::Kind::Image ? QImage(4, 4, QImage::Format_RGB32) : QImage(); }
    bool paused() const override { return isPaused; }
    bool hasEnded() const override { return isEnded; }
    void setPaused(bool p) override
    {
        isPaused = p;
        if (!p && std::exchange(isEnded, false))
            at = 0;   // Play starts it over
        emit transportChanged();
    }
    qint64 position() const override { return at; }
    qint64 duration() const override { return length; }
    void seek(qint64 ms) override
    {
        at = ms;
        emit positionChanged();
        if (std::exchange(isEnded, false))
            emit transportChanged();
    }
    void setPlayOnce(bool once) override { playOnce = once; }
    void setVolume(double v) override
    {
        volume = v;
        volumes << v;
    }
    void addTarget(QVideoSink *sink) override { targets << sink; }
    void removeTarget(QVideoSink *sink) override { targets.removeAll(sink); }
    void becomeReady() { emit ready(); }
    void fail(const QString &why) { emit failed(why); }
    // The last position a player reports may be just short of the length, so `at` stays as it is.
    void end()
    {
        isEnded = true;
        emit transportChanged();
        emit ended();
    }
    void setLength(qint64 ms)
    {
        length = ms;
        emit transportChanged();
    }

    const visualis::MediaAsset::Kind kind;
    QString path;
    bool running = false;
    int loads = 0;
    bool isPaused = false;
    bool isEnded = false;
    bool playOnce = false;
    double volume = 0;
    QList<double> volumes;   // every volume set, so a test sees a blip between event loop turns
    qint64 at = 0;
    qint64 length = 30'000;
    QList<QVideoSink *> targets;
};

#pragma once

#include "background/backgroundsource.h"

// A 2-minute video that decodes nothing and stays at the position the test seeks to. A test that needs
// frames sets them on the output's sink itself.
class FakeVideo : public BackgroundSource
{
public:
    void load(const QString &) override
    {
        QMetaObject::invokeMethod(this, &BackgroundSource::ready, Qt::QueuedConnection);
    }
    void stop() override {}
    bool paused() const override { return m_paused; }
    void setPaused(bool paused) override
    {
        if (paused == m_paused)
            return;
        m_paused = paused;
        emit transportChanged();
    }
    qint64 position() const override { return m_position; }
    qint64 duration() const override { return 120'000; }
    void seek(qint64 ms) override
    {
        m_position = ms;
        emit positionChanged();
    }

private:
    bool m_paused = false;
    qint64 m_position = 0;
};

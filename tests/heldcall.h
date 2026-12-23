#pragma once

#include <QSemaphore>

#include <atomic>

// A Keychain call that stays inside run() until the test calls release(), as a real one does
// while a Keychain dialog is open (#576). It gives up by itself after 10 seconds, so code that
// wrongly waits for it fails its test instead of hanging. One use only.
class HeldCall
{
public:
    // Returns whether release() let it go.
    bool run()
    {
        m_hasStarted = true;
        m_started.release();
        const bool released = m_gate.tryAcquire(1, kLimitMs);
        m_ended = true;
        m_end.release();
        return released;
    }
    void release() { m_gate.release(); }

    bool hasStarted() const { return m_hasStarted; }
    bool ended() const { return m_ended; }
    [[nodiscard]] bool waitUntilStarted() { return m_started.tryAcquire(1, kLimitMs); }
    [[nodiscard]] bool waitUntilEnded() { return m_end.tryAcquire(1, kLimitMs); }

private:
    static constexpr int kLimitMs = 10000;
    QSemaphore m_started;
    QSemaphore m_gate;
    QSemaphore m_end;
    std::atomic_bool m_hasStarted = false;
    std::atomic_bool m_ended = false;
};

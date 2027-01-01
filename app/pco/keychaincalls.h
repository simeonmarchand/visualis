#pragma once

#include "pco/poolcall.h"

#include <QFuture>
#include <QList>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <chrono>
#include <memory>
#include <utility>

class QObject;

// Runs one object's Keychain calls off the GUI thread, one at a time, in the order they were
// made. Make it a member of the object that owns the calls.
//
// A call can block for as long as a Keychain dialog stays open, and nothing can cancel it. The
// destructor waits a short time for saves and removals (#576). It doesn't wait for a read, because
// abandoning a read loses no data, unless an unfinished save or removal is queued behind it. It
// then drops the calls that haven't started and leaves a running call on its thread. It logs each
// save or removal that it abandons.
class KeychainCalls
{
public:
    // Long enough for a save that isn't waiting for a dialog.
    static constexpr std::chrono::milliseconds kQuitWait{2000};

    explicit KeychainCalls(QObject *owner);
    ~KeychainCalls();
    Q_DISABLE_COPY_MOVE(KeychainCalls)

    // Runs `work()` on the Keychain thread, then `done(result)` on the owner's thread. Skips `done`
    // if the owner is gone by then. `work` can outlive the owner, so it must not use the owner.
    template<typename Work, typename Done>
    void read(Work work, Done done)
    {
        start([quitting = m_quitting] { return !*quitting; }, std::move(work), std::move(done));
    }
    // Does the same for a save or removal. The log prints `what`, so never put a secret in it.
    template<typename Work, typename Done>
    void write(const QString &what, Work work, Done done)
    {
        m_writes.removeIf([](const Write &w) { return w.call.isFinished(); });
        m_writes.append({what, QFuture<void>(start([] { return true; }, std::move(work), std::move(done)))});
    }

    // For tests. Sets a different limit on the destructor's wait.
    void setQuitWait(std::chrono::milliseconds wait) { m_quitWait = wait; }

private:
    struct Write {
        QString what;
        QFuture<void> call;
    };

    template<typename Wanted, typename Work, typename Done>
    auto start(Wanted wanted, Work work, Done done)
    {
        return callOnPool(*m_pool, m_owner, std::move(work), std::move(done), std::move(wanted));
    }

    QObject *m_owner;
    std::unique_ptr<QThreadPool> m_pool;
    QList<Write> m_writes;   // in the order made
    std::shared_ptr<std::atomic_bool> m_quitting = std::make_shared<std::atomic_bool>(false);
    std::chrono::milliseconds m_quitWait = kQuitWait;
};

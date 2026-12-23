#pragma once

#include <QFuture>
#include <QList>
#include <QPromise>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <chrono>
#include <memory>
#include <type_traits>
#include <utility>

class QObject;

// Runs one object's Keychain calls off the GUI thread, one at a time, in the order made. Give it
// to its owner as a member.
//
// A call can block for as long as a Keychain dialog stays open, and nothing can cancel it. So the
// destructor never waits for a read, which has nothing to lose, and waits only a short time for
// saves and removals (#576). Then it drops the calls that haven't started and leaves a running one
// behind on its thread. Each save or removal given up this way is logged.
class KeychainCalls
{
public:
    // Long enough for a save that isn't waiting on a dialog.
    static constexpr std::chrono::milliseconds kQuitWait{2000};

    explicit KeychainCalls(QObject *owner);
    ~KeychainCalls();
    Q_DISABLE_COPY_MOVE(KeychainCalls)

    // Runs `work()` on the Keychain thread, then `done(result)` on the owner's thread unless the
    // owner is gone by then. `work` can outlive the owner, so it must not use it.
    template<typename Work, typename Done>
    void read(Work work, Done done)
    {
        start([quitting = m_quitting] { return !*quitting; }, std::move(work), std::move(done));
    }
    // The same for a save or removal. `what` names it in the log, so never put a secret in it.
    template<typename Work, typename Done>
    void write(const QString &what, Work work, Done done)
    {
        m_writes.removeIf([](const Write &w) { return w.call.isFinished(); });
        m_writes.append({what, QFuture<void>(start([] { return true; }, std::move(work), std::move(done)))});
    }

    // For tests: another limit on the destructor's wait.
    void setQuitWait(std::chrono::milliseconds wait) { m_quitWait = wait; }

private:
    struct Write {
        QString what;
        QFuture<void> call;
    };

    // `wanted()` is asked on the Keychain thread, just before the work.
    template<typename Wanted, typename Work, typename Done>
    auto start(Wanted wanted, Work work, Done done)
    {
        using Result = std::invoke_result_t<Work>;
        auto promise = std::make_shared<QPromise<Result>>();
        QFuture<Result> call = promise->future();
        // Safe even if the owner is destroyed just as the call ends: Qt keeps the two apart.
        call.then(m_owner, [done = std::move(done)](const Result &result) { done(result); });
        // Work that never runs destroys the promise, which cancels the call.
        m_pool->start([promise, wanted = std::move(wanted), work = std::move(work)] {
            if (!wanted())
                return;
            promise->start();
            promise->addResult(work());
            promise->finish();
        });
        return call;
    }

    QObject *m_owner;
    std::unique_ptr<QThreadPool> m_pool;
    QList<Write> m_writes;   // in the order made
    std::shared_ptr<std::atomic_bool> m_quitting = std::make_shared<std::atomic_bool>(false);
    std::chrono::milliseconds m_quitWait = kQuitWait;
};

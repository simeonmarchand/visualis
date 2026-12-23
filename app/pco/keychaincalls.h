#pragma once

#include <QString>
#include <QThreadPool>

#include <chrono>
#include <functional>
#include <memory>
#include <utility>

class QObject;

// Runs one object's Keychain calls off the GUI thread, one at a time, in the order made. Give it
// to its owner as a member.
//
// A call can block for as long as a Keychain dialog stays open, and nothing can cancel it. So the
// destructor waits only a short time for calls to finish, then gives up (#576): calls that haven't
// started are dropped, and one that's still running is left behind on its thread, cut off from the
// owner. Each save or removal given up this way is logged.
class KeychainCalls
{
public:
    // Long enough for calls that aren't waiting on a dialog.
    static constexpr std::chrono::milliseconds kQuitWait{2000};

    explicit KeychainCalls(QObject *owner);
    ~KeychainCalls();
    Q_DISABLE_COPY_MOVE(KeychainCalls)

    // Runs `work()` on the Keychain thread, then `done(result)` on the owner's thread unless the
    // owner is gone by then. `work` can outlive the owner, so it must not use it.
    template<typename Work, typename Done>
    void read(Work work, Done done)
    {
        start({}, std::move(work), std::move(done));
    }
    // The same for a save or removal. `what` names it in the log, so never put a secret in it.
    template<typename Work, typename Done>
    void write(const QString &what, Work work, Done done)
    {
        start(what, std::move(work), std::move(done));
    }

    // For tests: a shorter wait in the destructor.
    void setQuitWait(std::chrono::milliseconds wait) { m_quitWait = wait; }

private:
    struct Shared;

    template<typename Work, typename Done>
    void start(const QString &write, Work work, Done done)
    {
        enqueue(write, [work = std::move(work), done = std::move(done)]() -> std::function<void()> {
            return [done, result = work()] { done(result); };
        });
    }
    // `call` does the work and returns what to run on the owner's thread. `write` is empty for a read.
    void enqueue(const QString &write, std::function<std::function<void()>()> call);

    std::shared_ptr<Shared> m_shared;
    std::unique_ptr<QThreadPool> m_pool;
    std::chrono::milliseconds m_quitWait = kQuitWait;
};

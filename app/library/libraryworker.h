#pragma once

#include <QObject>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

class QThread;

// One thread for a job on the whole library, such as an export (#352) or an import (#540).
// Its disk reads have lower priority than the outputs' video reads, as a backup's do (#350),
// so the operator can keep working. The job must use only what it captures and `stop`, so
// Visualis can quit without waiting for it to finish.
class LibraryWorker : public QObject
{
    Q_OBJECT

public:
    // How long destroying a running worker, as quitting does, waits for its job to stop.
    static constexpr int kQuitWaitMs = 3000;

    using Job = std::function<void(const std::atomic_bool &stop)>;
    // Starts `job` at once. Tests pass `before`, which runs first on the thread.
    explicit LibraryWorker(Job job, const Job &before = {}, QObject *parent = nullptr);
    // Stops the job and waits up to kQuitWaitMs for it. A job that stops cleans up after itself,
    // such as an export removing its folder. After the wait, the thread finishes and deletes
    // itself on its own.
    ~LibraryWorker() override;

    // Asks the job to stop. The job checks `stop` between files.
    void stop() { *m_stop = true; }
    bool stopping() const { return *m_stop; }

signals:
    // The job has returned. Emitted on the thread that made the worker.
    void finished();

private:
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
    QThread *m_thread = nullptr;
};

// "1 song" or "2 songs", for the jobs' reports. `one` and `many` are whole translated phrases,
// such as tr("%1 song") and tr("%1 songs").
inline QString countText(int n, const QString &one, const QString &many)
{
    return (n == 1 ? one : many).arg(n);
}

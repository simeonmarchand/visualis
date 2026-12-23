#include "pco/keychaincalls.h"

#include <QDeadlineTimer>
#include <QLoggingCategory>
#include <QObject>
#include <QStringList>

#include <mutex>

Q_LOGGING_CATEGORY(lcKeychain, "visualis.keychain")

// Held by every call too, so one left behind never touches a destroyed KeychainCalls.
struct KeychainCalls::Shared {
    std::mutex mutex;
    QObject *owner;                 // null once the owner is being destroyed
    QStringList unfinishedWrites;   // in the order made, so the first to finish is the first here
};

KeychainCalls::KeychainCalls(QObject *owner)
    : m_shared(std::make_shared<Shared>())
    , m_pool(std::make_unique<QThreadPool>())
{
    m_shared->owner = owner;
    m_pool->setMaxThreadCount(1);
}

KeychainCalls::~KeychainCalls()
{
    const bool finished = m_pool->waitForDone(QDeadlineTimer(m_quitWait));
    m_pool->clear();
    QStringList givenUp;
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->owner = nullptr;
        givenUp = m_shared->unfinishedWrites;
    }
    for (const QString &what : std::as_const(givenUp))
        qCWarning(lcKeychain).noquote() << "gave up waiting for the Keychain; this may not have been done:" << what;
    // Leaked on purpose: ~QThreadPool waits for the running call with no time limit.
    if (!finished)
        static_cast<void>(m_pool.release());
}

void KeychainCalls::enqueue(const QString &write, std::function<std::function<void()>()> call)
{
    if (!write.isEmpty()) {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->unfinishedWrites << write;
    }
    m_pool->start([shared = m_shared, isWrite = !write.isEmpty(), call = std::move(call)] {
        std::function<void()> done = call();
        // Held while posting, so the owner can't be destroyed in the middle of it.
        const std::lock_guard lock(shared->mutex);
        if (isWrite)
            shared->unfinishedWrites.removeFirst();
        if (shared->owner)
            QMetaObject::invokeMethod(shared->owner, std::move(done), Qt::QueuedConnection);
    });
}

#include "pco/keychaincalls.h"

#include <QDeadlineTimer>
#include <QLoggingCategory>

#include <algorithm>

Q_LOGGING_CATEGORY(lcKeychain, "visualis.keychain")

KeychainCalls::KeychainCalls(QObject *owner)
    : m_owner(owner)
    , m_pool(std::make_unique<QThreadPool>())
{
    m_pool->setMaxThreadCount(1);
}

KeychainCalls::~KeychainCalls()
{
    *m_quitting = true;   // reads that haven't started are skipped, so only writes are waited for
    if (std::ranges::any_of(m_writes, [](const Write &w) { return !w.call.isFinished(); }))
        m_pool->waitForDone(QDeadlineTimer(m_quitWait));
    m_pool->clear();
    for (const Write &w : std::as_const(m_writes)) {
        if (w.call.isCanceled() || !w.call.isFinished())
            qCWarning(lcKeychain).noquote() << "gave up waiting for the Keychain; this may not have been done:" << w.what;
    }
    if (!m_pool->waitForDone(QDeadlineTimer(0))) {
        // Leaked on purpose: ~QThreadPool waits for the running call with no time limit. The thread
        // ends as soon as its call does.
        m_pool->setExpiryTimeout(0);
        static_cast<void>(m_pool.release());
    }
}

#include "library/deckwatch.h"

#include "library/diskio.h"

#include <QFutureWatcher>
#include <QPromise>
#include <QThread>

#include <algorithm>

using namespace visualis;

DeckWatch::DeckWatch(QObject *parent)
    : QObject(parent)
{
    setInterval(5000);
    connect(&m_timer, &QTimer::timeout, this, &DeckWatch::look);
    m_stallTimer.setSingleShot(true);
    connect(&m_stallTimer, &QTimer::timeout, this, [this] {
        m_stalled = true;
        emit changed();
    });
}

void DeckWatch::setInterval(int ms)
{
    m_timer.setInterval(ms);
    // Never under 2 s, so a test's short interval on a loaded machine doesn't count a slow look as
    // hung and flip the service list's rows with each look.
    m_stallTimer.setInterval(std::max(2 * ms, 2000));
}

void DeckWatch::watch(const QList<DeckSource> &sources)
{
    QHash<QUuid, DeckSource> byItem;
    for (const DeckSource &s : sources)
        byItem.insert(s.item, s);
    if (byItem == m_sources)
        return;
    m_sources = std::move(byItem);
    stop();
    if (m_sources.isEmpty()) {
        m_timer.stop();
        take({});
        return;
    }
    m_timer.start();
    look();
}

std::optional<DeckSource> DeckWatch::source(const QUuid &item) const
{
    const auto it = m_sources.constFind(item);
    return it == m_sources.constEnd() ? std::nullopt : std::optional(*it);
}

void DeckWatch::look()
{
    if (m_watcher)
        return;   // the look in hand ends first
    auto promise = std::make_shared<QPromise<States>>();
    m_watcher = new QFutureWatcher<States>(this);
    QFutureWatcher<States> *watcher = m_watcher;
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_watcher = nullptr;
        m_stallTimer.stop();
        m_lastLooked = QDateTime::currentDateTime();
        const bool recovered = std::exchange(m_stalled, false);
        const bool took = watcher->future().resultCount() > 0 && take(watcher->result());
        if (recovered && !took)
            emit changed();
    });
    watcher->setFuture(promise->future());
    m_stallTimer.start();
    QThread *thread = QThread::create([promise, sources = m_sources.values(), look = m_look] {
        throttleThreadDiskIo();
        promise->start();
        States states;
        for (const DeckSource &s : sources)
            states.insert(s.item, look(s));
        promise->addResult(states);
        promise->finish();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);   // behind the outputs and the operator window
}

void DeckWatch::stop()
{
    m_stallTimer.stop();
    if (std::exchange(m_stalled, false))
        emit changed();   // a new look, of other decks, decides
    if (!m_watcher)
        return;
    // Nothing reads this scan's result. The thread exits when the scan finishes.
    m_watcher->disconnect(this);
    m_watcher->deleteLater();
    m_watcher = nullptr;
}

bool DeckWatch::take(const States &states)
{
    if (states == m_states)
        return false;
    m_states = states;
    emit changed();
    return true;
}

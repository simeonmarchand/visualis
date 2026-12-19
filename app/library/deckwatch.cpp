#include "library/deckwatch.h"

#include "library/diskio.h"

#include <QFutureWatcher>
#include <QPromise>
#include <QThread>

using namespace visualis;

DeckWatch::DeckWatch(QObject *parent)
    : QObject(parent)
{
    m_timer.setInterval(5000);
    connect(&m_timer, &QTimer::timeout, this, &DeckWatch::look);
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
        if (watcher->future().resultCount() > 0)
            take(watcher->result());
    });
    watcher->setFuture(promise->future());
    QThread *thread = QThread::create([promise, sources = m_sources.values()] {
        throttleThreadDiskIo();
        promise->start();
        States states;
        for (const DeckSource &s : sources)
            states.insert(s.item, deckState(s));
        promise->addResult(states);
        promise->finish();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);   // behind the outputs and the operator window
}

void DeckWatch::stop()
{
    if (!m_watcher)
        return;
    // Nothing reads this scan's result. The thread exits when the scan finishes.
    m_watcher->disconnect(this);
    m_watcher->deleteLater();
    m_watcher = nullptr;
}

void DeckWatch::take(const States &states)
{
    if (states == m_states)
        return;
    m_states = states;
    emit changed();
}

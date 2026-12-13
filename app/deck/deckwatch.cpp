#include "deck/deckwatch.h"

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

DeckWatch::~DeckWatch()
{
    if (m_watcher)
        m_watcher->disconnect(this);   // the thread ends on its own; its result goes nowhere
}

void DeckWatch::watch(const QList<DeckSource> &sources)
{
    if (sources == m_sources)
        return;
    m_sources = sources;
    if (m_watcher)
        m_stale = true;
    if (m_sources.isEmpty()) {
        m_timer.stop();
        take({});
        return;
    }
    m_timer.start();
    look();
}

void DeckWatch::look()
{
    if (m_watcher)
        return;   // the look in hand ends first; a stale one looks again when it does
    m_stale = false;
    auto promise = std::make_shared<QPromise<States>>();
    m_watcher = new QFutureWatcher<States>(this);
    QFutureWatcher<States> *watcher = m_watcher;
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_watcher = nullptr;
        if (watcher->future().resultCount() == 0)
            return;
        if (std::exchange(m_stale, false)) {
            if (!m_sources.isEmpty())
                look();
            return;
        }
        take(watcher->result());
    });
    watcher->setFuture(promise->future());
    QThread *thread = QThread::create([promise, sources = m_sources] {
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

void DeckWatch::take(const States &states)
{
    if (states == m_states)
        return;
    m_states = states;
    emit changed();
}

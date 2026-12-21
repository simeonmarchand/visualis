#include "library/libraryworker.h"
#include "library/libraryfiles.h"

#include <QDeadlineTimer>
#include <QThread>

LibraryWorker::LibraryWorker(Job job, const Job &before, QObject *parent) : QObject(parent)
{
    m_thread = QThread::create([stop = m_stop, job = std::move(job), before] {
        visualis::yieldDiskToOthers();
        if (before)
            before(*stop);
        job(*stop);
    });
    connect(m_thread, &QThread::finished, this, &LibraryWorker::finished);
    m_thread->start(QThread::LowPriority);
}

LibraryWorker::~LibraryWorker()
{
    *m_stop = true;
    disconnect(m_thread, nullptr, this, nullptr);
    if (m_thread->wait(QDeadlineTimer(kQuitWaitMs))) {
        delete m_thread;
        return;
    }
    connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
    if (m_thread->isFinished())
        m_thread->deleteLater();
}

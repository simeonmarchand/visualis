#pragma once

#include "library/mediadownload.h"

#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QSet>
#include <QStringList>
#include <QQmlEngine>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <map>
#include <memory>

// This is a fake iCloud. It sets which files are placeholders and what reading one does.
class FakeCloud
{
public:
    MediaDownload::FileAccess access(const std::shared_ptr<FakeCloud> &self) const
    {
        return {
            .needsDownload = [self](const QString &path) { return self->isAway(path); },
            .download = [self](const QString &path, const std::atomic_bool &stop) { return self->read(path, stop); },
            .freeBytes = [self](const QString &) { self->noteThread(); return self->freeBytes.load(); },
        };
    }

    void remove(const QStringList &paths)
    {
        QMutexLocker lock(&m_mutex);
        for (const QString &path : paths)
            m_away.insert(QFileInfo(path).fileName());
    }
    // Reading this file fails, or ends without downloading it.
    void breakFile(const QString &path, bool readSucceeds)
    {
        QMutexLocker lock(&m_mutex);
        m_broken[QFileInfo(path).fileName()] = readSucceeds;
    }
    // The file is on this Mac now, and nothing here read it.
    void arrive(const QString &path)
    {
        QMutexLocker lock(&m_mutex);
        m_away.remove(QFileInfo(path).fileName());
    }
    void repairAll()
    {
        QMutexLocker lock(&m_mutex);
        m_broken.clear();
    }
    // How often a file was read, whether or not that worked.
    int readsOf(const QString &path) const
    {
        QMutexLocker lock(&m_mutex);
        return m_reads.value(QFileInfo(path).fileName());
    }
    // The names of the files that were downloaded, in order.
    QStringList downloaded() const
    {
        QMutexLocker lock(&m_mutex);
        return m_downloaded;
    }

    std::atomic<qint64> freeBytes = 100'000'000'000;
    std::atomic_bool hang = false;      // a read doesn't return while this is set, even when it's stopped
    std::atomic_int hanging = 0;        // how many reads are waiting because of that
    std::atomic_int checks = 0;         // how often a file was checked
    std::atomic_bool onGuiThread = false;   // something here ran on the GUI thread

private:
    void noteThread()
    {
        if (QThread::isMainThread())
            onGuiThread = true;
    }
    bool isAway(const QString &path)
    {
        noteThread();
        ++checks;
        QMutexLocker lock(&m_mutex);
        return m_away.contains(QFileInfo(path).fileName());
    }
    bool read(const QString &path, const std::atomic_bool &stop)
    {
        noteThread();
        ++hanging;
        while (hang)
            QThread::msleep(2);
        --hanging;
        if (stop)
            return false;
        QMutexLocker lock(&m_mutex);
        const QString name = QFileInfo(path).fileName();
        ++m_reads[name];
        if (const auto broken = m_broken.find(name); broken != m_broken.end())
            return broken->second;
        m_away.remove(name);
        m_downloaded << name;
        return true;
    }

    mutable QMutex m_mutex;
    QSet<QString> m_away;
    std::map<QString, bool> m_broken;
    QStringList m_downloaded;
    QHash<QString, int> m_reads;
};

// Stops the app's own media download from looking at the test's files, and returns whether it's quiet. It would
// find them on this Mac, so a mark that the test sets would disappear a few seconds later.
[[nodiscard]] inline bool quietMediaDownload(QQmlEngine &engine)
{
    using std::chrono::hours;
    auto *download = engine.singletonInstance<MediaDownload *>("Visualis.Ui", "MediaDownload");
    download->setTiming({.afterOpening = hours(1), .afterRun = hours(1), .afterFailure = hours(1),
                         .whileLive = hours(1), .look = hours(1)});
    return QTest::qWaitFor([download] { return !download->running(); });
}

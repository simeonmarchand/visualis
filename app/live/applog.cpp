#include "live/applog.h"

#include "live/reveallog.h"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QThread>

#include <memory>

namespace {

struct AppLogState
{
    QMutex mutex;
    std::shared_ptr<visualis::RotatingLog> log;
    QString filePath;
    QtMessageHandler previous = nullptr;
    bool installed = false;
    std::function<bool(const QString &)> revealHandler;
    QList<QPointer<AppLog>> instances;
};

AppLogState &state()
{
    // Immortal: logMessageHandler may still be called during late static teardown if
    // another message handler was installed above ours.
    static auto *s = new AppLogState();
    return *s;
}

thread_local bool t_inLogHandler = false;

void logMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    std::shared_ptr<visualis::RotatingLog> log;
    QtMessageHandler previous = nullptr;
    {
        QMutexLocker lock(&state().mutex);
        log = state().log;
        previous = state().previous;
    }

    if (log && !t_inLogHandler && type != QtDebugMsg) {
        t_inLogHandler = true;
        auto clearGuard = qScopeGuard([] { t_inLogHandler = false; });
        const QString category = context.category ? QString::fromUtf8(context.category) : QString();
        log->writeLine(visualis::RotatingLog::formatEntry(type, category, message));
    }

    if (previous)
        previous(type, context, message);
}

void notifyInstances()
{
    QList<QPointer<AppLog>> sameThread;
    QThread *const current = QThread::currentThread();
    {
        QMutexLocker lock(&state().mutex);
        state().instances.removeIf([](const QPointer<AppLog> &p) { return p.isNull(); });
        for (const QPointer<AppLog> &inst : std::as_const(state().instances)) {
            if (!inst)
                continue;
            // ~AppLog() acquires state().mutex before ~QObject(), so posting queued calls
            // to other-thread instances while locked avoids a cross-thread UAF.
            if (inst->thread() == current)
                sameThread.append(inst);
            else
                QMetaObject::invokeMethod(inst, &AppLog::filePathChanged, Qt::QueuedConnection);
        }
    }
    for (const QPointer<AppLog> &inst : sameThread) {
        if (inst)
            emit inst->filePathChanged();
    }
}

} // namespace

AppLog::AppLog(QObject *parent)
    : QObject(parent)
{
    QMutexLocker lock(&state().mutex);
    state().instances.append(this);
}

AppLog::~AppLog()
{
    QMutexLocker lock(&state().mutex);
    state().instances.removeAll(this);
}

QString AppLog::defaultLogPath()
{
#ifdef Q_OS_MACOS
    return QDir(QDir::homePath()).filePath(QStringLiteral("Library/Logs/Visualis/visualis.log"));
#else
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath(QStringLiteral("logs/visualis.log"));
#endif
}

bool AppLog::startSession(const QString &filePath, qint64 maxBytes, int keepFiles)
{
    if (filePath.isEmpty())
        return false;

    const QString absolutePath = QFileInfo(filePath).absoluteFilePath();
    auto next = std::make_shared<visualis::RotatingLog>(absolutePath, maxBytes, keepFiles);
    if (!next->ensureExists())
        return false;

    bool changed = false;
    {
        QMutexLocker lock(&state().mutex);
        changed = (state().filePath != absolutePath);
        state().log = std::move(next);
        state().filePath = absolutePath;
        if (!state().installed) {
            state().previous = qInstallMessageHandler(logMessageHandler);
            state().installed = true;
        }
    }

    if (changed)
        notifyInstances();
    return true;
}

void AppLog::stopSession()
{
    bool changed = false;
    {
        QMutexLocker lock(&state().mutex);
        state().log.reset();
        changed = !state().filePath.isEmpty();
        state().filePath.clear();
        if (state().installed) {
            const QtMessageHandler prev = state().previous;
            const QtMessageHandler current = qInstallMessageHandler(prev);
            if (current == logMessageHandler || current == prev) {
                state().installed = false;
                state().previous = nullptr;
            } else {
                // Another handler was installed above ours; leave it intact while our
                // handler stays a pure pass-through to `prev`.
                qInstallMessageHandler(current);
            }
        }
    }

    if (changed)
        notifyInstances();
}

QString AppLog::activeFilePath()
{
    QMutexLocker lock(&state().mutex);
    return state().filePath;
}

void AppLog::setRevealHandlerForTest(std::function<bool(const QString &)> handler)
{
    QMutexLocker lock(&state().mutex);
    state().revealHandler = std::move(handler);
}

bool AppLog::start(const QString &filePath, qint64 maxBytes, int keepFiles)
{
    return startSession(filePath, maxBytes, keepFiles);
}

void AppLog::stop()
{
    stopSession();
}

bool AppLog::reveal()
{
    std::shared_ptr<visualis::RotatingLog> log;
    QString path;
    std::function<bool(const QString &)> handler;
    {
        QMutexLocker lock(&state().mutex);
        log = state().log;
        path = state().filePath;
        handler = state().revealHandler;
    }
    if (path.isEmpty())
        return false;
    if (log)
        log->ensureExists();
    if (handler)
        return handler(path);
    return revealLogFile(path);
}

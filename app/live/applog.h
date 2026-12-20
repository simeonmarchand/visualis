#pragma once

#include "library/rotatinglog.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>

// Rotating application log for diagnosing a service afterwards (#355).
// Captures Qt info/warning/critical/fatal messages (not high-rate debug traces) into a
// size-rotating log file while forwarding everything to the previous Qt message handler.
class AppLog : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString filePath READ filePath NOTIFY filePathChanged)

public:
    // Stops the process-wide logging session on scope exit (used by main()).
    struct SessionGuard
    {
        SessionGuard() = default;
        ~SessionGuard() { AppLog::stopSession(); }
        SessionGuard(const SessionGuard &) = delete;
        SessionGuard &operator=(const SessionGuard &) = delete;
    };

    explicit AppLog(QObject *parent = nullptr);
    ~AppLog() override;

    // Default rotating log path: ~/Library/Logs/Visualis/visualis.log on macOS,
    // AppLocalDataLocation/logs/visualis.log elsewhere.
    static QString defaultLogPath();

    // Starts or switches the process-wide rotating log session. Safe to call before the
    // QML engine is created so startup warnings are captured too.
    static bool startSession(const QString &filePath,
                             qint64 maxBytes = visualis::RotatingLog::kDefaultMaxBytes,
                             int keepFiles = visualis::RotatingLog::kDefaultKeepFiles);
    static void stopSession();
    static QString activeFilePath();

    // Test seam so unit/UI tests can verify reveal() without launching Finder.
    static void setRevealHandlerForTest(std::function<bool(const QString &)> handler);

    QString filePath() const { return activeFilePath(); }
    bool start(const QString &filePath,
               qint64 maxBytes = visualis::RotatingLog::kDefaultMaxBytes,
               int keepFiles = visualis::RotatingLog::kDefaultKeepFiles);
    void stop();

    // Ensures the active log file exists and reveals it in the system file manager.
    Q_INVOKABLE bool reveal();

signals:
    void filePathChanged();
};

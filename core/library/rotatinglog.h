#pragma once

#include <QDateTime>
#include <QFile>
#include <QMutex>
#include <QString>
#include <QtLogging>

namespace visualis {

// Thread-safe size-rotating UTF-8 log file (#355). Writes one line per entry, rotates
// base -> base.1 -> ... -> base.<keepFiles> when the next entry would push the active
// file past maxBytes, and fails soft (returns false, never logs or throws) when the path
// is unwritable.
class RotatingLog
{
public:
    static constexpr qint64 kDefaultMaxBytes = 2 * 1024 * 1024;
    static constexpr int kDefaultKeepFiles = 5;

    explicit RotatingLog(QString filePath, qint64 maxBytes = kDefaultMaxBytes, int keepFiles = kDefaultKeepFiles);
    ~RotatingLog();

    RotatingLog(const RotatingLog &) = delete;
    RotatingLog &operator=(const RotatingLog &) = delete;

    QString filePath() const { return m_filePath; }
    qint64 maxBytes() const { return m_maxBytes; }
    int keepFiles() const { return m_keepFiles; }

    // Ensures the parent folder and active log file exist (e.g. before revealing in Finder).
    bool ensureExists();

    // Appends one sanitized line terminated with '\n', rotating first if needed, and flushes.
    bool writeLine(const QString &line);

    // Formats a Qt log message as one timestamped line suitable for writeLine().
    static QString formatEntry(QtMsgType type, const QString &category, const QString &message,
                               const QDateTime &timestampUtc = QDateTime::currentDateTimeUtc());

    // Path of rotated backup `index` (1-based): "<basePath>.<index>".
    static QString rotatedPath(const QString &basePath, int index);

private:
    bool openLocked();
    bool rotateLocked();

    const QString m_filePath;
    const qint64 m_maxBytes;
    const int m_keepFiles;
    mutable QMutex m_mutex;
    QFile m_file;
};

} // namespace visualis

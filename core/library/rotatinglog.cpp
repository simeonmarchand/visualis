#include "library/rotatinglog.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>

namespace visualis {

namespace {

QString sanitizeLine(const QString &line)
{
    QString out;
    out.reserve(line.size());
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar ch = line[i];
        if (ch == QLatin1Char('\r')) {
            if (i + 1 < line.size() && line[i + 1] == QLatin1Char('\n'))
                ++i;
            out.append(QLatin1Char(' '));
        } else if (ch == QLatin1Char('\n')) {
            out.append(QLatin1Char(' '));
        } else {
            out.append(ch);
        }
    }
    return out;
}

QString levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return QStringLiteral("DEBUG");
    case QtInfoMsg: return QStringLiteral("INFO");
    case QtWarningMsg: return QStringLiteral("WARN");
    case QtCriticalMsg: return QStringLiteral("CRIT");
    case QtFatalMsg: return QStringLiteral("FATAL");
    }
    return QStringLiteral("INFO");
}

} // namespace

RotatingLog::RotatingLog(QString filePath, qint64 maxBytes, int keepFiles)
    : m_filePath(filePath.isEmpty() ? QString() : QFileInfo(filePath).absoluteFilePath())
    , m_maxBytes(qMax<qint64>(1, maxBytes))
    , m_keepFiles(qMax(0, keepFiles))
{
}

RotatingLog::~RotatingLog()
{
    QMutexLocker lock(&m_mutex);
    if (m_file.isOpen())
        m_file.close();
}

bool RotatingLog::ensureExists()
{
    QMutexLocker lock(&m_mutex);
    if (m_file.isOpen() && !QFileInfo::exists(m_filePath))
        m_file.close();
    return openLocked();
}

bool RotatingLog::writeLine(const QString &line)
{
    QMutexLocker lock(&m_mutex);
    if (!openLocked())
        return false;

    QByteArray bytes = sanitizeLine(line).toUtf8();
    bytes.append('\n');

    const qint64 currentSize = m_file.size();
    if (currentSize > 0 && currentSize + bytes.size() > m_maxBytes) {
        if (!rotateLocked())
            return false;
    }

    if (m_file.write(bytes) != bytes.size())
        return false;
    return m_file.flush();
}

QString RotatingLog::formatEntry(QtMsgType type, const QString &category, const QString &message,
                                 const QDateTime &timestampUtc)
{
    const QDateTime ts = timestampUtc.isValid() ? timestampUtc.toUTC() : QDateTime::currentDateTimeUtc();
    const QString cat = (category.isEmpty() || category == QLatin1String("default"))
        ? QStringLiteral("app")
        : category;
    return QStringLiteral("%1 %2 %3: %4")
        .arg(ts.toString(Qt::ISODateWithMs), levelName(type), cat, message);
}

QString RotatingLog::rotatedPath(const QString &basePath, int index)
{
    return basePath + QLatin1Char('.') + QString::number(index);
}

bool RotatingLog::openLocked()
{
    if (m_file.isOpen())
        return true;
    if (m_filePath.isEmpty())
        return false;

    const QString parent = QFileInfo(m_filePath).absolutePath();
    if (parent.isEmpty() || !QDir().mkpath(parent))
        return false;

    m_file.setFileName(m_filePath);
    return m_file.open(QIODevice::WriteOnly | QIODevice::Append);
}

bool RotatingLog::rotateLocked()
{
    if (m_file.isOpen())
        m_file.close();

    if (m_keepFiles == 0) {
        m_file.setFileName(m_filePath);
        return m_file.open(QIODevice::WriteOnly | QIODevice::Truncate);
    }

    // Shift oldest backups first; remove destination before rename so Windows succeeds too.
    QFile::remove(rotatedPath(m_filePath, m_keepFiles));
    for (int i = m_keepFiles - 1; i >= 1; --i) {
        const QString src = rotatedPath(m_filePath, i);
        if (QFile::exists(src)) {
            const QString dst = rotatedPath(m_filePath, i + 1);
            QFile::remove(dst);
            QFile::rename(src, dst);
        }
    }
    if (QFile::exists(m_filePath)) {
        const QString firstBackup = rotatedPath(m_filePath, 1);
        QFile::remove(firstBackup);
        QFile::rename(m_filePath, firstBackup);
    }

    m_file.setFileName(m_filePath);
    return m_file.open(QIODevice::WriteOnly | QIODevice::Truncate);
}

} // namespace visualis

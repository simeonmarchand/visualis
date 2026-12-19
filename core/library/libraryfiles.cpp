#include "library/libraryfiles.h"
#include "media/mediafiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <QSqlQuery>
#include <QStorageInfo>

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <unistd.h>
#endif

#include <limits>

namespace visualis {

QString hashOf(const QString &file)
{
    return file.section(u'/', -1).section(u'.', 0, 0);
}

DatabaseCopy copyDatabase(const QString &databasePath, const QString &target)
{
    DatabaseCopy copy;
    copy.error = withConnection(databasePath, QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=5000"),
                                [&](QSqlDatabase &db) {
                                    QSqlQuery q(db);
                                    q.prepare(QStringLiteral("VACUUM INTO ?"));
                                    q.addBindValue(target);
                                    return q.exec() ? QString() : q.lastError().text();
                                });
    if (!copy.error.isEmpty()) {
        copy.error = QStringLiteral("couldn't copy the library: %1").arg(copy.error);
        return copy;
    }
    // VACUUM INTO leaves the file in the OS's cache. If someone pulls the drive after "Backed up"
    // appears, the file could come back empty.
    if (QFile f(target); !f.open(QIODevice::ReadWrite) || !syncToDisk(f)) {
        copy.error = QStringLiteral("couldn't write the copy of the library to the disk");
        return copy;
    }
    copy.error = withConnection(target, QStringLiteral("QSQLITE_OPEN_READONLY"), [&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("PRAGMA quick_check")) || !q.next() || q.value(0).toString() != u"ok")
            return QStringLiteral("it isn't a whole database");
        if (!q.exec(QStringLiteral("PRAGMA user_version")) || !q.next())
            return QStringLiteral("its schema version can't be read");
        copy.schemaVersion = q.value(0).toInt();
        return QString();
    });
    if (!copy.error.isEmpty())
        copy.error = QStringLiteral("the copy of the library is damaged: %1").arg(copy.error);
    return copy;
}

bool inPool(const QString &pool, const MediaFile &m)
{
    const QFileInfo there(QDir(pool).filePath(m.file));
    return there.isFile() && there.size() == m.size;
}

bool writeSynced(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.flush() && syncToDisk(f);
}

void syncFolder(const QString &folder)
{
#ifdef Q_OS_WIN
    Q_UNUSED(folder);   // not done on Windows yet: it needs FlushFileBuffers on a folder handle
#else
    const int fd = ::open(QFile::encodeName(folder).constData(), O_RDONLY);
    bool ok = false;
    if (fd >= 0) {
#ifdef F_FULLFSYNC
        ok = ::fcntl(fd, F_FULLFSYNC) == 0;
#endif
        ok = ok || ::fsync(fd) == 0;
        ::close(fd);
    }
    if (!ok)
        qWarning("backup: couldn't sync the folder %s to the disk", qPrintable(QDir::toNativeSeparators(folder)));
#endif
}

MediaCopy copyMedia(const QList<MediaFile> &media, const QString &from, const QString &to, bool verify,
                    const std::atomic_bool *stop, const std::function<bool(const MediaFile &, const QString &)> &failed)
{
    MediaCopy out;
    QSet<QString> folders;
    for (const MediaFile &m : media) {
        if (inPool(to, m))
            continue;
        const PartialCopy copy = copyToPartial(QDir(from).filePath(m.file), to, std::numeric_limits<qint64>::max(), stop);
        if (copy.cancelled) {
            out.cancelled = true;
            break;
        }
        QString error = copy.error;
        if (copy.ok() && verify && !m.file.startsWith(QStringLiteral("thumbs/")) && copy.hash != hashOf(m.file)) {
            QFile::remove(copy.path);
            error = QStringLiteral("its content doesn't match its name");
        } else if (copy.ok()) {
            error = publishPartial(copy.path, to, m.file).error;
        }
        if (!error.isEmpty()) {
            if (!failed(m, error))
                break;
            continue;
        }
        ++out.copied;
        folders.insert(QFileInfo(QDir(to).filePath(m.file)).absolutePath());
    }
    if (!folders.isEmpty())
        folders.insert(QDir(to).absolutePath());   // it may have new subfolders
    for (const QString &folder : folders)
        syncFolder(folder);
    return out;
}

QString roomError(qint64 needed, const QString &folder)
{
    const qint64 free = QStorageInfo(folder).bytesAvailable();
    if (free < 0 || needed <= free)
        return {};
    const QLocale locale;
    return QStringLiteral("there isn't room in %1: the media needs %2 and %3 is free.")
        .arg(QDir::toNativeSeparators(folder), locale.formattedDataSize(needed), locale.formattedDataSize(free));
}

} // namespace visualis

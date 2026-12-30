#include "library/libraryfiles.h"
#include "media/mediafiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSqlQuery>
#include <QStorageInfo>

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <unistd.h>
#endif
#ifdef Q_OS_MACOS
#include <sys/resource.h>
#endif

#include <limits>

namespace visualis {

namespace {

const QString kPartialSuffix = QStringLiteral(".partial");

// The key a file name takes in FolderWriter: APFS treats names that differ only in case or
// Unicode form as one file.
QString sameFileKey(const QString &name)
{
    return name.normalized(QString::NormalizationForm_C).toCaseFolded();
}

// File systems limit a name to 255 bytes, and APFS and ext4 count UTF-8 bytes. So the stem is
// budgeted in UTF-8 bytes, with room left for a collision tag " (n)", the longest suffix,
// ".visualis-presentation.json" at 27 bytes, and QSaveFile's temporary ".XXXXXX".
// 120 + 16 + 27 + 7 bytes stays well under 255.
constexpr qsizetype kMaxStemBytes = 120;
constexpr qsizetype kMaxTagBytes = 16;

// The longest prefix of `s` that fits in `maxBytes` of UTF-8, never splitting a character.
QString leftUtf8(const QString &s, qsizetype maxBytes)
{
    qsizetype bytes = 0;
    qsizetype i = 0;
    while (i < s.size()) {
        const bool pair = s[i].isHighSurrogate() && i + 1 < s.size() && s[i + 1].isLowSurrogate();
        const char32_t cp = pair ? QChar::surrogateToUcs4(s[i], s[i + 1]) : s[i].unicode();
        // A lone surrogate is written as U+FFFD, which takes 3 bytes.
        const int n = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        if (bytes + n > maxBytes)
            break;
        bytes += n;
        i += pair ? 2 : 1;
    }
    return s.left(i);
}

} // namespace

void yieldDiskToOthers()
{
#ifdef Q_OS_MACOS
    setiopolicy_np(IOPOL_TYPE_DISK, IOPOL_SCOPE_THREAD, IOPOL_THROTTLE);
#endif
}

QString hashOf(const QString &file)
{
    return file.section(u'/', -1).section(u'.', 0, 0);
}

bool isMediaName(const QString &file)
{
    const QString hash = hashOf(file);
    return file.startsWith(QStringLiteral("thumbs/")) ? isValidHash(hash) && file == thumbnailFile(hash)
                                                      : isValidMediaFile(file, hash);
}

QList<MediaFile> mediaFiles(const QString &mediaFolder)
{
    QList<MediaFile> files;
    static const QRegularExpression prefix(QStringLiteral("^[0-9a-f]{2}$"));
    const QDir media(mediaFolder);
    for (const QFileInfo &sub : media.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        const bool thumbs = sub.fileName() == u"thumbs";
        if (!thumbs && !prefix.match(sub.fileName()).hasMatch())
            continue;
        for (const QFileInfo &f : QDir(sub.absoluteFilePath()).entryInfoList(QDir::Files | QDir::NoSymLinks)) {
            const QString file = sub.fileName() + u'/' + f.fileName();
            if (isMediaName(file))
                files << MediaFile{file, f.size()};
        }
    }
    return files;
}

DatabaseCopy copyDatabase(const QString &databasePath, const QString &target, Durable durable)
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
    if (QFile f(target); durable == Durable::Yes && (!f.open(QIODevice::ReadWrite) || !syncToDisk(f))) {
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
        qWarning("library files: couldn't sync the folder %s to the disk", qPrintable(QDir::toNativeSeparators(folder)));
#endif
}

MediaCopy copyMedia(const QList<MediaFile> &media, const QString &from, const QString &to, bool verify,
                    const std::atomic_bool *stop,
                    const std::function<bool(const MediaFile &, const QString &error, bool sourceFailed)> &failed)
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
        bool sourceFailed = copy.sourceFailed;
        if (copy.ok() && verify && !m.file.startsWith(QStringLiteral("thumbs/")) && copy.hash != hashOf(m.file)) {
            QFile::remove(copy.path);
            error = QStringLiteral("its content doesn't match its name");
            sourceFailed = true;
        } else if (copy.ok()) {
            error = publishPartial(copy.path, to, m.file).error;
        }
        if (!error.isEmpty()) {
            if (!failed(m, error, sourceFailed))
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

StagedFolder::StagedFolder(const QString &parent, const QString &stamp) : m_parent(parent), m_name(stamp)
{
    const QDir dir(parent);
    for (int n = 2; QFileInfo::exists(dir.filePath(m_name)) || QFileInfo::exists(dir.filePath(m_name + kPartialSuffix)); ++n)
        m_name = stamp + QStringLiteral(" %1").arg(n);
    m_partial = dir.filePath(m_name + kPartialSuffix);
    if (!QDir().mkdir(m_partial)) {   // not mkpath: a parent on a drive that's gone isn't created again
        m_error = QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(m_partial));
        m_partial.clear();
    }
}

StagedFolder::~StagedFolder()
{
    if (!m_published && !m_partial.isEmpty())
        QDir(m_partial).removeRecursively();
}

QString StagedFolder::publish()
{
    if (m_partial.isEmpty())
        return {};
    syncFolder(m_partial);
    const QString final = QDir(m_parent).filePath(m_name);
    if (!QDir().rename(m_partial, final))
        return {};
    m_published = true;
    syncFolder(m_parent);
    return final;
}

QString fileNameStem(const QString &title)
{
    // Replace what macOS, Windows, or Linux won't accept in a file name.
    static const QRegularExpression unsafe(QStringLiteral(R"([/\\:*?"<>|\x00-\x1f])"));
    QString name = QString(title).replace(unsafe, "-").simplified();
    while (name.startsWith('.'))
        name.remove(0, 1);
    if (name.isEmpty())
        name = QStringLiteral("Untitled");
    // Windows reads the part before the first dot, whatever the extension, as a device.
    static const QRegularExpression device(QStringLiteral("^(CON|PRN|AUX|NUL|CONIN\\$|CONOUT\\$|COM[1-9\u00b9\u00b2\u00b3]|LPT[1-9\u00b9\u00b2\u00b3]) *$"),
                                           QRegularExpression::CaseInsensitiveOption);
    const QString base = name.section(u'.', 0, 0);
    if (device.match(base).hasMatch())
        name.insert(base.size(), u'_');
    return leftUtf8(name, kMaxStemBytes);
}

QString freeFileName(const QString &stem, const QString &suffix, const std::function<bool(const QString &name)> &taken)
{
    QString name = stem + suffix;
    for (int n = 2; taken(name); ++n) {
        const QString tag = QStringLiteral(" (%1)").arg(n);
        Q_ASSERT(tag.toUtf8().size() <= kMaxTagBytes);
        name = stem + tag + suffix;
    }
    return name;
}

FolderWriter::Written FolderWriter::write(const QString &title, const QByteArray &json)
{
    if (!QFileInfo(m_folder).isDir() && !QDir().mkdir(m_folder))   // as in StagedFolder
        return {{}, QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(m_folder))};
    // The folder is new, so this writer made any file that is already there. The file system treats that
    // file's name and this one as the same.
    const QString name = freeFileName(fileNameStem(title), m_suffix, [this](const QString &n) {
        return m_used.contains(sameFileKey(n)) || QFileInfo::exists(QDir(m_folder).filePath(n));
    });
    m_used.insert(sameFileKey(name));
    QSaveFile f(QDir(m_folder).filePath(name));
    if (!f.open(QIODevice::WriteOnly) || f.write(json) < 0 || !f.commit())
        return {{}, f.errorString()};
    return {name, {}};
}

} // namespace visualis

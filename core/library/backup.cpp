#include "library/backup.h"
#include "library/library.h"
#include "media/mediafiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QLockFile>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QUuid>

#include <QSysInfo>

#include <algorithm>
#include <chrono>
#include <limits>

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <unistd.h>
#endif

namespace visualis {

namespace {

const QString kBackupsFolder = QStringLiteral("Visualis Backups");
const QString kPoolFolder = QStringLiteral("media");
const QString kDatabaseFile = QStringLiteral("library.sqlite");
const QString kManifestFile = QStringLiteral("manifest.json");
const QString kLockFile = QStringLiteral("backup.lock");
const QString kPartialSuffix = QStringLiteral(".partial");
const QString kLibraryIdSetting = QStringLiteral("backup_library_id");
constexpr int kManifestFormat = 1;

struct MediaFile {
    QString file;   // relative to media/
    qint64 size = 0;
};

// The hash in a media file's or thumbnail's name.
QString hashOf(const QString &file)
{
    return file.section(u'/', -1).section(u'.', 0, 0);
}

// The library's media files, as paths relative to media/. It matches only the names Visualis
// gives them, such as "ab/<hash>.ext" and "thumbs/<hash>.jpg", which removeUnusedMediaFiles also
// matches. It skips imports in progress in .partial, links, and anything else in the folder.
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
            const QString hash = hashOf(file);
            if (thumbs ? isValidHash(hash) && file == thumbnailFile(hash) : isValidMediaFile(file, hash))
                files << MediaFile{file, f.size()};
        }
    }
    return files;
}

// Opens the database at `path` on its own connection, runs `use` on it and closes it. Returns
// an empty string on success, or the reason it failed.
template <typename Use>
QString withConnection(const QString &path, const QString &options, Use use)
{
    const QString name = QStringLiteral("backup-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString error;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        db.setConnectOptions(options);
        error = db.open() ? use(db) : db.lastError().text();
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return error;
}

struct DatabaseCopy {
    QString error;
    int schemaVersion = 0;
};

// Writes a consistent copy of the database at `databasePath` to `target` with VACUUM INTO, on its
// own read-only connection. In WAL mode the library can keep writing meanwhile. Then checks that
// the copy is a complete database and returns its schema version for the manifest.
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

// Whether the shared folder `pool` already has `m`. Names are content hashes, so a file with the
// same name and size is the same file.
bool inPool(const QString &pool, const MediaFile &m)
{
    const QFileInfo there(QDir(pool).filePath(m.file));
    return there.isFile() && there.size() == m.size;
}

struct MediaCopy {
    QString error;
    bool cancelled = false;
    int filesCopied = 0;
    QSet<QString> gone;      // deleted from the library since it was listed: no longer in it
    QSet<QString> folders;   // the folders of `pool` that files were moved into
};

// Copies the files of `media` that `pool` doesn't have yet. Like an import into a library, it
// copies each file through the .partial folder of `pool` and syncs it to the disk. See
// mediafiles.h.
MediaCopy copyNewMedia(const QList<MediaFile> &media, const QString &mediaFolder, const QString &pool,
                       const std::atomic_bool *stop)
{
    MediaCopy out;
    for (const MediaFile &m : media) {
        if (inPool(pool, m))
            continue;
        const QString source = QDir(mediaFolder).filePath(m.file);
        const PartialCopy copy = copyToPartial(source, pool, std::numeric_limits<qint64>::max(), stop);
        if (copy.cancelled) {
            out.cancelled = true;
            return out;
        }
        const QString error = copy.ok() ? publishPartial(copy.path, pool, m.file).error : copy.error;
        if (!copy.ok() && !QFileInfo::exists(source)) {
            out.gone.insert(m.file);
            continue;
        }
        if (!error.isEmpty()) {
            out.error = QStringLiteral("couldn't copy %1: %2").arg(QDir::toNativeSeparators(source), error);
            return out;
        }
        ++out.filesCopied;
        out.folders.insert(QFileInfo(QDir(pool).filePath(m.file)).absolutePath());
    }
    if (!out.folders.isEmpty())
        out.folders.insert(QDir(pool).absolutePath());   // it may have new subfolders
    return out;
}

bool writeSynced(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.flush() && syncToDisk(f);
}

struct Manifest {
    QString libraryId;
    QDateTime created;
    QSet<QString> hashes;   // of the media files it lists
};

struct Snapshot {
    QString path;
    Manifest manifest;
};

// The backups of every library in `root`, newest first. Names in `unreadable` a folder that looks
// like a backup but its manifest can't be read, because a newer Visualis wrote it, it is
// damaged, or a synced folder hasn't downloaded it yet. That backup may still need its media.
struct Scan {
    QList<Snapshot> backups;
    QString unreadable;   // the first such folder's name, or empty
};

Scan scan(const QDir &root)
{
    Scan out;
    for (const QFileInfo &dir : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (dir.fileName() == kPoolFolder || dir.fileName().endsWith(kPartialSuffix))
            continue;
        const QDir folder(dir.absoluteFilePath());
        const QStringList names = folder.entryList(QDir::Files | QDir::Hidden | QDir::System);
        const bool looksLikeOne = std::any_of(names.begin(), names.end(), [](const QString &n) {
            return n.contains(kManifestFile) || n.contains(kDatabaseFile);
        });
        if (!looksLikeOne)
            continue;   // not Visualis's
        QFile f(folder.filePath(kManifestFile));
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        Manifest m;
        m.libraryId = o.value(QStringLiteral("library")).toString();
        m.created = QDateTime::fromString(o.value(QStringLiteral("created")).toString(), Qt::ISODate);
        if (o.value(QStringLiteral("format")).toInt() != kManifestFormat || !m.created.isValid()
            || m.libraryId.isEmpty() || !names.contains(kDatabaseFile)) {
            if (out.unreadable.isEmpty())
                out.unreadable = dir.fileName();
            continue;
        }
        for (const QJsonValue &v : o.value(QStringLiteral("media")).toArray())
            m.hashes.insert(hashOf(v.toObject().value(QStringLiteral("file")).toString()));
        out.backups << Snapshot{folder.absolutePath(), m};
    }
    std::stable_sort(out.backups.begin(), out.backups.end(), [](const Snapshot &a, const Snapshot &b) {
        return a.manifest.created > b.manifest.created;
    });
    return out;
}

// Keeps the backup `made` just now and the newest `keep` - 1 other backups of `libraryId`, and
// removes the rest. The new one counts first, whatever the dates of the others: one dated in the
// future (the Mac's clock was ahead) never pushes it out. Then removes the shared media files
// that no remaining backup lists, unless some backup's manifest can't be read; returns that
// backup's folder name. Runs only after a backup succeeds, so a failing drive never loses the old
// backups.
QString prune(const QDir &root, const QString &libraryId, int keep, const QString &made)
{
    const Scan found = scan(root);
    QSet<QString> needed;
    int ours = 1;   // the new one
    for (const Snapshot &s : found.backups) {
        const bool isNew = QFileInfo(s.path).fileName() == made;
        // One that can't be removed (locked files, another user's) stays whole, with its media.
        if (!isNew && s.manifest.libraryId == libraryId && ++ours > keep && QDir(s.path).removeRecursively())
            continue;
        needed.unite(s.manifest.hashes);
    }
    if (found.unreadable.isEmpty())
        removeUnusedMediaFiles(root.filePath(kPoolFolder), needed);
    return found.unreadable;
}

// Waits until the entries of `folder` (a file renamed into it, say) are on the disk, as
// syncToDisk does for a file's data. A volunteer may pull the drive as soon as "Backed up" shows.
bool syncFolder(const QString &folder)
{
#ifdef Q_OS_WIN
    Q_UNUSED(folder);
    return true;   // Windows has no directory sync; NTFS journals the rename
#else
    const int fd = ::open(QFile::encodeName(folder).constData(), O_RDONLY);
    if (fd < 0)
        return false;
    bool ok = false;
#ifdef F_FULLFSYNC
    ok = ::fcntl(fd, F_FULLFSYNC) == 0;
#endif
    ok = ok || ::fsync(fd) == 0;
    ::close(fd);
    return ok;
#endif
}

} // namespace

QString backupLibraryId(Library &library)
{
    QString id = library.setting(kLibraryIdSetting);
    if (id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!library.setSetting(kLibraryIdSetting, id).ok())
            return {};
    }
    return id;
}

BackupResult backUpLibrary(const BackupSource &library, const QString &backupFolder, int keep, const QDateTime &now,
                           const std::atomic_bool *stop)
{
    BackupResult result;
    // Never create the folder. If its drive is unplugged, creating the path would put the backup
    // on the Mac's own disk.
    if (!QFileInfo(backupFolder).isDir()) {
        result.error = QStringLiteral("the backup folder %1 isn't there. If it's on a drive, plug the drive in.")
                           .arg(QDir::toNativeSeparators(backupFolder));
        return result;
    }
    // A media folder on an unplugged drive: a backup without media would, after `keep` of them,
    // let the shared media go.
    if (!QFileInfo(library.mediaFolder).isDir()) {
        result.error = QStringLiteral("the library's media folder %1 isn't there. If it's on a drive, plug the drive in.")
                           .arg(QDir::toNativeSeparators(library.mediaFolder));
        return result;
    }
    const QDir root(QDir(backupFolder).filePath(kBackupsFolder));
    const QString pool = root.filePath(kPoolFolder);
    if (!QDir().mkpath(root.path())) {
        result.error = QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(root.path()));
        return result;
    }
    // Hold the lock for the whole backup. Otherwise another Visualis backing up into this folder
    // would take this backup's parts for leftovers and remove them. Stale only when the process
    // that took it is gone, never by age, as a first backup can run for many minutes; a crashed
    // Visualis's lock is taken over.
    QLockFile lock(root.filePath(kLockFile));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        QString host;
        if (lock.error() != QLockFile::LockFailedError)
            result.error = QStringLiteral("can't write to %1. The drive may be read-only.")
                               .arg(QDir::toNativeSeparators(backupFolder));
        else if (lock.getLockInfo(nullptr, &host, nullptr) && !host.isEmpty() && host != QSysInfo::machineHostName())
            result.error = QStringLiteral("another backup into %1 is running on %2. If that Mac isn't running "
                                          "Visualis, delete backup.lock in the Visualis Backups folder.")
                               .arg(QDir::toNativeSeparators(backupFolder), host);
        else
            result.error = QStringLiteral("another backup into %1 is running. Try again when it's done.")
                               .arg(QDir::toNativeSeparators(backupFolder));
        return result;
    }
    // The parts an interrupted backup left behind, for example when the Mac slept or someone
    // pulled the drive.
    for (const QFileInfo &dir : root.entryInfoList({QStringLiteral("*") + kPartialSuffix}, QDir::Dirs | QDir::NoSymLinks))
        QDir(dir.absoluteFilePath()).removeRecursively();
    removeStalePartialCopies(pool, std::chrono::seconds(0));

    const QString stamp = now.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HHmmss"));
    QString name = stamp;
    for (int n = 2; QFileInfo::exists(root.filePath(name)); ++n)
        name = stamp + QStringLiteral(" %1").arg(n);
    const QString partial = root.filePath(name + kPartialSuffix);
    if (!QDir().mkpath(partial)) {
        result.error = QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(partial));
        return result;
    }
    // No early return leaves part of this backup behind.
    auto fail = [&](const QString &error) {
        QDir(partial).removeRecursively();
        result.error = error;
        return result;
    };
    auto stopped = [&] {
        QDir(partial).removeRecursively();
        result.cancelled = true;
        return result;
    };
    if (stop && *stop)
        return stopped();

    const DatabaseCopy database = copyDatabase(library.databasePath, QDir(partial).filePath(kDatabaseFile));
    if (!database.error.isEmpty())
        return fail(database.error);
    if (stop && *stop)
        return stopped();

    const QList<MediaFile> media = mediaFiles(library.mediaFolder);
    qint64 needed = 0;
    for (const MediaFile &m : media)
        needed += inPool(pool, m) ? 0 : m.size;
    if (const qint64 free = QStorageInfo(root.path()).bytesAvailable(); free >= 0 && needed > free) {
        const QLocale locale;
        return fail(QStringLiteral("there isn't room in %1: the media needs %2 and %3 is free.")
                        .arg(QDir::toNativeSeparators(backupFolder), locale.formattedDataSize(needed),
                             locale.formattedDataSize(free)));
    }
    const MediaCopy copied = copyNewMedia(media, library.mediaFolder, pool, stop);
    if (copied.cancelled)
        return stopped();
    if (!copied.error.isEmpty())
        return fail(copied.error);
    for (const QString &folder : copied.folders) {
        if (!syncFolder(folder))
            return fail(QStringLiteral("couldn't write %1 to the disk").arg(QDir::toNativeSeparators(folder)));
    }
    result.filesCopied = copied.filesCopied;

    QJsonArray listed;
    for (const MediaFile &m : media) {
        if (!copied.gone.contains(m.file))
            listed.append(QJsonObject{{QStringLiteral("file"), m.file}, {QStringLiteral("size"), m.size}});
    }
    const QJsonObject manifest{
        {QStringLiteral("format"), kManifestFormat},
        {QStringLiteral("library"), library.libraryId},
        {QStringLiteral("created"), now.toUTC().toString(Qt::ISODate)},
        {QStringLiteral("schemaVersion"), database.schemaVersion},
        {QStringLiteral("media"), listed},
    };
    if (!writeSynced(QDir(partial).filePath(kManifestFile), QJsonDocument(manifest).toJson()))
        return fail(QStringLiteral("couldn't write the backup's manifest"));
    const QString final = root.filePath(name);
    if (!QDir().rename(partial, final))
        return fail(QStringLiteral("couldn't finish the backup in %1").arg(QDir::toNativeSeparators(root.path())));
    if (!syncFolder(root.path()))
        return fail(QStringLiteral("couldn't write the backup to the disk in %1").arg(QDir::toNativeSeparators(root.path())));
    result.snapshot = final;
    result.cleanupBlockedBy = prune(root, library.libraryId, std::max(keep, 1), name);
    return result;
}

QList<BackupEntry> listBackups(const QString &backupFolder, const QString &libraryId)
{
    QList<BackupEntry> entries;
    for (const Snapshot &s : scan(QDir(QDir(backupFolder).filePath(kBackupsFolder))).backups) {
        if (s.manifest.libraryId == libraryId)
            entries << BackupEntry{s.path, s.manifest.created};
    }
    return entries;
}

bool backupDue(BackupSchedule schedule, const QDateTime &last, const QDateTime &now)
{
    using namespace std::chrono_literals;
    if (schedule == BackupSchedule::Off)
        return false;
    if (!last.isValid() || last > now)
        return true;
    const auto interval = schedule == BackupSchedule::Daily ? 20h : 24h * 7 - 4h;
    return last.secsTo(now) >= std::chrono::seconds(interval).count();
}

} // namespace visualis

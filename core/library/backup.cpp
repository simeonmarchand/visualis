#include "library/backup.h"
#include "library/library.h"
#include "media/mediafiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QLockFile>
#include <QMutex>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QSysInfo>
#include <QUuid>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <limits>
#include <optional>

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
const QString kBeforeRestoreKey = QStringLiteral("beforeRestore");
const QString kRestoreFolder = QStringLiteral("restore.partial");   // in the library's folder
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

// Whether `file`, relative to media/, is a name Visualis gives a media file or a thumbnail.
bool isMediaName(const QString &file)
{
    const QString hash = hashOf(file);
    return file.startsWith(QStringLiteral("thumbs/")) ? isValidHash(hash) && file == thumbnailFile(hash)
                                                      : isValidMediaFile(file, hash);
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
            if (isMediaName(file))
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

bool writeSynced(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.flush() && syncToDisk(f);
}

struct Manifest {
    QString libraryId;
    QDateTime created;
    bool beforeRestore = false;
    QList<MediaFile> media;   // the files it lists, each a name Visualis gives
    QSet<QString> hashes;     // of those files
};

// The manifest in backup folder `folder`, or nothing when it's missing, damaged, or of a format
// this version of Visualis can't read.
std::optional<Manifest> readManifest(const QDir &folder)
{
    QFile f(folder.filePath(kManifestFile));
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    Manifest m;
    m.libraryId = o.value(QStringLiteral("library")).toString();
    m.created = QDateTime::fromString(o.value(QStringLiteral("created")).toString(), Qt::ISODate);
    m.beforeRestore = o.value(kBeforeRestoreKey).toBool();
    if (o.value(QStringLiteral("format")).toInt() != kManifestFormat || !m.created.isValid() || m.libraryId.isEmpty()
        || !QFileInfo(folder.filePath(kDatabaseFile)).isFile())
        return std::nullopt;
    for (const QJsonValue &v : o.value(QStringLiteral("media")).toArray()) {
        const QJsonObject entry = v.toObject();
        const QString file = entry.value(QStringLiteral("file")).toString();
        m.hashes.insert(hashOf(file));
        // A name Visualis doesn't give is never joined to a path.
        if (isMediaName(file))
            m.media << MediaFile{file, entry.value(QStringLiteral("size")).toInteger()};
    }
    return m;
}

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
        const std::optional<Manifest> m = readManifest(folder);
        if (!m) {
            if (out.unreadable.isEmpty())
                out.unreadable = dir.fileName();
            continue;
        }
        out.backups << Snapshot{folder.absolutePath(), *m};
    }
    std::stable_sort(out.backups.begin(), out.backups.end(), [](const Snapshot &a, const Snapshot &b) {
        return a.manifest.created > b.manifest.created;
    });
    return out;
}

// Keeps the backup `made` just now and the newest `keep` - 1 other backups of `libraryId`, and
// removes the rest. The new one counts first, whatever the dates of the others: one dated in the
// future (the Mac's clock was ahead) never pushes it out. Backups made before a restore are
// counted apart, with their own `keep`: a restore never pushes out a regular backup, which may be
// the one it restores, and a restore and its undo don't push out two. Then removes the shared
// media files that no remaining backup lists, unless some backup's manifest can't be read;
// returns that backup's folder name. Runs only after a backup succeeds, so a failing drive never
// loses the old backups.
QString prune(const QDir &root, const QString &libraryId, int keep, const QString &made)
{
    const Scan found = scan(root);
    QSet<QString> needed;
    int ours[2] = {0, 0};   // regular, made before a restore
    for (const Snapshot &s : found.backups) {
        if (QFileInfo(s.path).fileName() == made)
            ++ours[s.manifest.beforeRestore];   // the new one
    }
    for (const Snapshot &s : found.backups) {
        const bool isNew = QFileInfo(s.path).fileName() == made;
        // One that can't be removed (locked files, another user's) stays whole, with its media.
        if (!isNew && s.manifest.libraryId == libraryId && ++ours[s.manifest.beforeRestore] > keep
            && QDir(s.path).removeRecursively())
            continue;
        needed.unite(s.manifest.hashes);
    }
    if (found.unreadable.isEmpty())
        removeUnusedMediaFiles(root.filePath(kPoolFolder), needed);
    return found.unreadable;
}

// Waits until the entries of `folder` (a file renamed into it, say) are on the disk, as
// syncToDisk does for a file's data. A volunteer may pull the drive as soon as "Backed up" shows.
// Best effort, as SQLite treats it: some filesystems (FUSE, some cloud folders) can't sync a
// folder, and failing every backup there would be worse.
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

struct MediaCopy {
    bool cancelled = false;
    int copied = 0;
};

// Copies from folder `from` the files of `media` that folder `to` doesn't have yet. As in an
// import into a library, each file goes through the .partial folder of `to` and is synced to
// disk. So are the folders it is copied into. See mediafiles.h. With `verify`, a copy whose
// content doesn't match the hash in its name fails. A thumbnail is named by its video's hash,
// so it isn't checked. When a file fails, the copy calls `failed` with the file and the reason.
// `failed` returns whether to go on.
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

// Why `needed` bytes of media don't fit on the disk of `folder`. Empty when they fit or the
// disk's free space can't be read.
QString roomError(qint64 needed, const QString &folder)
{
    const qint64 free = QStorageInfo(folder).bytesAvailable();
    if (free < 0 || needed <= free)
        return {};
    const QLocale locale;
    return QStringLiteral("there isn't room in %1: the media needs %2 and %3 is free.")
        .arg(QDir::toNativeSeparators(folder), locale.formattedDataSize(needed), locale.formattedDataSize(free));
}

struct PoolCopy {
    QString error;
    bool cancelled = false;
    int filesCopied = 0;
    QSet<QString> gone;   // deleted from the library since it was listed: no longer in it
};

// For a backup into `backupFolder`, copies into the shared folder `pool` the library's media
// files that `pool` doesn't have yet. Fails at the first file it can't copy, unless that file
// is gone from the library.
PoolCopy copyToPool(const QList<MediaFile> &media, const QString &mediaFolder, const QString &pool,
                    const QString &backupFolder, const std::atomic_bool *stop)
{
    PoolCopy out;
    qint64 needed = 0;
    for (const MediaFile &m : media)
        needed += inPool(pool, m) ? 0 : m.size;
    if (out.error = roomError(needed, backupFolder); !out.error.isEmpty())
        return out;
    const MediaCopy copied = copyMedia(media, mediaFolder, pool, false, stop, [&](const MediaFile &m, const QString &error) {
        const QString source = QDir(mediaFolder).filePath(m.file);
        if (!QFileInfo::exists(source)) {
            out.gone.insert(m.file);
            return true;
        }
        out.error = QStringLiteral("couldn't copy %1: %2").arg(QDir::toNativeSeparators(source), error);
        return false;
    });
    out.cancelled = copied.cancelled;
    out.filesCopied = copied.copied;
    return out;
}

// The "Visualis Backups" folder that holds the backup in folder `backup`.
QDir backupRoot(const QDir &backup)
{
    return QDir(QFileInfo(backup.absolutePath()).absolutePath());
}

QString notABackup(const QDir &backup)
{
    return QStringLiteral("%1 isn't a backup this Visualis can read.").arg(QDir::toNativeSeparators(backup.path()));
}

// The backup folders whose lock this process holds. A lock naming this process that isn't in
// here was left behind, because the drive went away before the lock could be deleted.
struct HeldRoots
{
    QMutex mutex;
    QSet<QString> roots;   // guarded by mutex
};

// Never destroyed: a backup still running at quit can reach ~RootLock after the static
// destructors, and would find a freed set.
HeldRoots &heldRoots()
{
    static HeldRoots *held = new HeldRoots;
    return *held;
}

// The host name QLockFile writes into a lock: %COMPUTERNAME% on Windows, which differs from the
// DNS name machineHostName() returns there.
QString lockHostName()
{
#ifdef Q_OS_WIN
    return qEnvironmentVariable("COMPUTERNAME");
#else
    return QSysInfo::machineHostName();
#endif
}

// Holds backup.lock in `root` until destroyed, or says why it couldn't.
class RootLock
{
public:
    RootLock(const QDir &root, const QString &backupFolder)
        : m_lock(root.filePath(kLockFile))
        , m_root(QFileInfo(root.path()).canonicalFilePath())
    {
        // Stale only when the process that took it is gone, never by age: a first backup can run
        // for many minutes. A crashed Visualis's lock is taken over.
        m_lock.setStaleLockTime(0);
        HeldRoots &roots = heldRoots();
        QMutexLocker locked(&roots.mutex);
        qint64 pid = 0;
        QString host;
        bool held = m_lock.tryLock(0);
        if (!held && m_lock.error() == QLockFile::LockFailedError && m_lock.getLockInfo(&pid, &host, nullptr)
            && pid == QCoreApplication::applicationPid() && host == lockHostName()
            && !roots.roots.contains(m_root)) {
            m_lock.removeStaleLockFile();
            held = m_lock.tryLock(0);
        }
        if (held) {
            roots.roots.insert(m_root);
        } else if (m_lock.error() != QLockFile::LockFailedError) {
            m_error = QStringLiteral("can't write to %1. The drive may be read-only.").arg(QDir::toNativeSeparators(backupFolder));
        } else if (!host.isEmpty() && host != lockHostName()) {
            m_error = QStringLiteral("another backup into %1 is running on %2. If that Mac isn't running "
                                     "Visualis, delete backup.lock in the Visualis Backups folder.")
                          .arg(QDir::toNativeSeparators(backupFolder), host);
        } else {
            m_error = QStringLiteral("another backup into %1 is running. Try again when it's done.")
                          .arg(QDir::toNativeSeparators(backupFolder));
        }
    }
    ~RootLock()
    {
        if (!m_error.isEmpty())
            return;
        HeldRoots &roots = heldRoots();
        QMutexLocker locked(&roots.mutex);
        m_lock.unlock();
        roots.roots.remove(m_root);
    }
    RootLock(const RootLock &) = delete;
    RootLock &operator=(const RootLock &) = delete;

    QString error() const { return m_error; }

private:
    QLockFile m_lock;
    QString m_root;
    QString m_error;
};

// Counts what the database on `db` holds. A table that an older schema lacks counts as 0.
LibraryCounts countTables(const QSqlDatabase &db)
{
    auto count = [&](const QString &table) {
        QSqlQuery q(db);
        return q.exec(QStringLiteral("SELECT COUNT(*) FROM ") + table) && q.next() ? q.value(0).toInt() : 0;
    };
    return {count(QStringLiteral("song")), count(QStringLiteral("service")), count(QStringLiteral("media_asset")),
            count(QStringLiteral("presentation"))};
}

} // namespace

LibraryCounts countLibrary(Library &library)
{
    return countTables(library.database());
}

BackupSummary inspectBackup(const QString &backup)
{
    BackupSummary summary;
    const QDir folder(backup);
    const std::optional<Manifest> manifest = readManifest(folder);
    if (!manifest) {
        summary.error = notABackup(folder);
        return summary;
    }
    summary.created = manifest->created;
    summary.libraryId = manifest->libraryId;
    summary.beforeRestore = manifest->beforeRestore;
    summary.error = withConnection(folder.filePath(kDatabaseFile), QStringLiteral("QSQLITE_OPEN_READONLY"), [&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("PRAGMA user_version")) || !q.next())
            return QStringLiteral("its library can't be read: %1").arg(q.lastError().text());
        summary.schemaVersion = q.value(0).toInt();
        summary.counts = countTables(db);
        return QString();
    });
    if (summary.ok() && summary.schemaVersion > Library::latestVersion())
        summary.error = QStringLiteral("This backup was made by a newer Visualis (schema %1; this version reads up to %2). "
                                       "Update Visualis on this Mac, then restore it.")
                            .arg(summary.schemaVersion)
                            .arg(Library::latestVersion());
    const QString pool = backupRoot(folder).filePath(kPoolFolder);
    for (const MediaFile &m : manifest->media)
        summary.missingMedia += inPool(pool, m) ? 0 : 1;
    return summary;
}

RestoreResult stageRestore(const QString &backup, const QString &libraryFolder, const std::atomic_bool *stop)
{
    RestoreResult result;
    const QDir folder(backup);
    const std::optional<Manifest> manifest = readManifest(folder);
    if (!manifest) {
        result.error = notABackup(folder);
        return result;
    }
    const QDir root = backupRoot(folder);
    // A read-only folder fails here with a message that says so. The restore backs the library
    // up into the same folder before it replaces it, so it needs to write there anyway.
    const RootLock lock(root, QFileInfo(root.absolutePath()).absolutePath());
    if (!lock.error().isEmpty()) {
        result.error = lock.error();
        return result;
    }
    const QString staging = QDir(libraryFolder).filePath(kRestoreFolder);
    QDir(staging).removeRecursively();   // left by a restore that didn't finish
    auto cleanUp = qScopeGuard([&] { QDir(staging).removeRecursively(); });
    auto fail = [&](const QString &error) {
        result.error = error;
        return result;
    };
    auto stopped = [&] {
        result.cancelled = true;
        return result;
    };
    if (!QDir().mkpath(staging))
        return fail(QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(staging)));
    const QString staged = Library::databasePath(staging);
    if (!QFile::copy(folder.filePath(kDatabaseFile), staged))
        return fail(QStringLiteral("couldn't copy the backup's library from %1").arg(QDir::toNativeSeparators(backup)));
    // A backup copied off a read-only disc keeps its read-only permissions, and the copy has to be
    // writable to be migrated.
    QFile::setPermissions(staged, QFile::permissions(staged) | QFile::WriteOwner | QFile::WriteUser);
    {
        // Opening it migrates an older schema and refuses a newer one or a damaged file.
        const Library::OpenResult opened = Library::open(staging);
        if (!opened.library)
            return fail(opened.message);
        result.counts = countLibrary(*opened.library);
    }
    if (stop && *stop)
        return stopped();

    const QString pool = root.filePath(kPoolFolder);
    const QString mediaFolder = Library::mediaPath(libraryFolder);
    // This library's media is copied into the backup folder now, while the library is open, so
    // the backup that finishRestore makes with the library closed has little left to copy.
    const PoolCopy saved = copyToPool(mediaFiles(mediaFolder), mediaFolder, pool,
                                      QFileInfo(root.absolutePath()).absolutePath(), stop);
    if (saved.cancelled)
        return stopped();
    if (!saved.error.isEmpty())
        return fail(saved.error);

    qint64 needed = 0;
    for (const MediaFile &m : manifest->media)
        needed += inPool(mediaFolder, m) || !inPool(pool, m) ? 0 : m.size;
    if (const QString room = roomError(needed, libraryFolder); !room.isEmpty())
        return fail(room);
    // A file that's missing, unreadable or damaged is skipped and counted. The rest of the
    // library is still worth restoring, and the skipped file's items show as missing media.
    const MediaCopy restored = copyMedia(manifest->media, pool, mediaFolder, true, stop, [&](const MediaFile &, const QString &) {
        ++result.mediaMissing;
        return true;
    });
    if (restored.cancelled)
        return stopped();
    result.mediaCopied = restored.copied;
    cleanUp.dismiss();
    return result;
}

FinishResult finishRestore(const QString &libraryFolder, const QString &libraryId, const QString &backupFolder,
                           int keep, const QDateTime &now)
{
    FinishResult result;
    auto cleanUp = qScopeGuard([&] { discardRestore(libraryFolder); });
    // Held until the swap is done, so no other Visualis opens the database meanwhile.
    QString inUse;
    const std::unique_ptr<QLockFile> lock = Library::lock(libraryFolder, &inUse);
    if (!lock) {
        result.error = inUse;
        return result;
    }
    const QString staged = Library::databasePath(QDir(libraryFolder).filePath(kRestoreFolder));
    const QString database = Library::databasePath(libraryFolder);
    if (!QFileInfo(staged).isFile()) {
        result.error = QStringLiteral("the backup's copy of the library is gone from %1").arg(QDir::toNativeSeparators(libraryFolder));
        return result;
    }
    // Changes still in the old database's log would be lost, or applied to the new database.
    for (const QString &log : {database + QStringLiteral("-wal"), database + QStringLiteral("-journal"),
                               staged + QStringLiteral("-wal"), staged + QStringLiteral("-journal")}) {
        if (QFileInfo(log).size() > 0) {
            result.error = QStringLiteral("another program has the library open. Quit it, then restore again.");
            return result;
        }
    }
    // With the library closed, the backup is the library exactly as it's replaced.
    BackupSource before{database, Library::mediaPath(libraryFolder), libraryId};
    before.beforeRestore = true;
    // backUpLibrary reads through a read-only connection. That connection can't open a WAL
    // database after a clean close removed its shared-memory file. This connection keeps the
    // shared-memory file in place while backUpLibrary runs.
    const QString opened = withConnection(database, {}, [&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM sqlite_master")))
            return q.lastError().text();
        result.before = backUpLibrary(before, backupFolder, keep, now);
        return QString();
    });
    if (!opened.isEmpty()) {
        result.error = QStringLiteral("the library couldn't be read: %1").arg(opened);
        return result;
    }
    if (!result.before.ok()) {
        result.error = QStringLiteral("the library couldn't be backed up first: %1").arg(result.before.error);
        return result;
    }
    if (QFile f(staged); !f.open(QIODevice::ReadWrite) || !syncToDisk(f)) {
        result.error = QStringLiteral("couldn't write the restored library to the disk");
        return result;
    }
    QFile::remove(database + QStringLiteral("-wal"));
    QFile::remove(database + QStringLiteral("-shm"));
    // One rename replaces the old file, so a crash leaves one database or the other whole.
    std::error_code error;
    std::filesystem::rename(QFileInfo(staged).filesystemFilePath(), QFileInfo(database).filesystemFilePath(), error);
    if (error) {
        result.error = QStringLiteral("couldn't replace the library: %1").arg(QString::fromStdString(error.message()));
        return result;
    }
    syncFolder(QDir(libraryFolder).absolutePath());
    return result;
}

void discardRestore(const QString &libraryFolder)
{
    QDir(QDir(libraryFolder).filePath(kRestoreFolder)).removeRecursively();
}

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
    const bool firstBackup = !QFileInfo::exists(root.path());
    if (!QDir().mkpath(root.path())) {
        result.error = QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(root.path()));
        return result;
    }
    if (firstBackup)
        syncFolder(backupFolder);
    // Hold the lock for the whole backup. Otherwise another Visualis backing up into this folder
    // would take this backup's parts for leftovers and remove them.
    const RootLock lock(root, backupFolder);
    if (!lock.error().isEmpty()) {
        result.error = lock.error();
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
    const PoolCopy copied = copyToPool(media, library.mediaFolder, pool, backupFolder, stop);
    if (copied.cancelled)
        return stopped();
    if (!copied.error.isEmpty())
        return fail(copied.error);
    result.filesCopied = copied.filesCopied;

    QJsonArray listed;
    for (const MediaFile &m : media) {
        if (!copied.gone.contains(m.file))
            listed.append(QJsonObject{{QStringLiteral("file"), m.file}, {QStringLiteral("size"), m.size}});
    }
    QJsonObject manifest{
        {QStringLiteral("format"), kManifestFormat},
        {QStringLiteral("library"), library.libraryId},
        {QStringLiteral("created"), now.toUTC().toString(Qt::ISODate)},
        {QStringLiteral("schemaVersion"), database.schemaVersion},
        {QStringLiteral("media"), listed},
    };
    if (library.beforeRestore)
        manifest.insert(kBeforeRestoreKey, true);
    if (!writeSynced(QDir(partial).filePath(kManifestFile), QJsonDocument(manifest).toJson()))
        return fail(QStringLiteral("couldn't write the backup's manifest"));
    syncFolder(partial);
    const QString final = root.filePath(name);
    if (!QDir().rename(partial, final))
        return fail(QStringLiteral("couldn't finish the backup in %1").arg(QDir::toNativeSeparators(root.path())));
    syncFolder(root.path());
    result.snapshot = final;
    result.cleanupBlockedBy = prune(root, library.libraryId, std::max(keep, 1), name);
    return result;
}

QList<BackupEntry> listBackups(const QString &backupFolder, const QString &libraryId)
{
    QList<BackupEntry> entries = listBackups(backupFolder);
    entries.removeIf([&](const BackupEntry &e) { return e.libraryId != libraryId; });
    return entries;
}

QList<BackupEntry> listBackups(const QString &backupFolder)
{
    QList<BackupEntry> entries;
    for (const Snapshot &s : scan(QDir(QDir(backupFolder).filePath(kBackupsFolder))).backups)
        entries << BackupEntry{s.path, s.manifest.created, s.manifest.libraryId, s.manifest.beforeRestore};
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

#include "library/backup.h"
#include "library/libraryfiles.h"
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
    const MediaCopy copied = copyMedia(media, mediaFolder, pool, false, stop, [&](const MediaFile &m, const QString &error, bool) {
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
        summary.error = QStringLiteral("it was made by a newer Visualis (schema %1; this version reads up to %2). "
                                       "Update Visualis on this Mac, then restore it.")
                            .arg(summary.schemaVersion)
                            .arg(Library::latestVersion());
    const QString pool = backupRoot(folder).filePath(kPoolFolder);
    for (const MediaFile &m : manifest->media)
        summary.missingMedia += inPool(pool, m) ? 0 : 1;
    return summary;
}

RestoreResult stageRestore(const QString &backup, const QString &libraryFolder, const std::atomic_bool *stop,
                           bool saveCurrentMedia)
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
    if (saveCurrentMedia) {
        // This library's media is copied into the backup folder now, while the library is open, so
        // the backup that finishRestore makes with the library closed has little left to copy.
        const PoolCopy saved = copyToPool(mediaFiles(mediaFolder), mediaFolder, pool,
                                          QFileInfo(root.absolutePath()).absolutePath(), stop);
        if (saved.cancelled)
            return stopped();
        if (!saved.error.isEmpty())
            return fail(saved.error);
    }

    qint64 needed = 0;
    for (const MediaFile &m : manifest->media)
        needed += inPool(mediaFolder, m) || !inPool(pool, m) ? 0 : m.size;
    if (const QString room = roomError(needed, libraryFolder); !room.isEmpty())
        return fail(room);
    // A file that's missing, unreadable or damaged is skipped and counted. The rest of the
    // library is still worth restoring, and the skipped file's items show as missing media.
    const MediaCopy restored = copyMedia(manifest->media, pool, mediaFolder, true, stop, [&](const MediaFile &, const QString &, bool) {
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

FinishResult finishRestoreUnopenable(const QString &libraryFolder, const QDateTime &now)
{
    FinishResult result;
    auto cleanUp = qScopeGuard([&] { discardRestore(libraryFolder); });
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
    for (const QString &log : {staged + QStringLiteral("-wal"), staged + QStringLiteral("-journal")}) {
        if (QFileInfo(log).size() > 0) {
            result.error = QStringLiteral("another program has the library open. Quit it, then restore again.");
            return result;
        }
    }
    if (QFile f(staged); !f.open(QIODevice::ReadWrite) || !syncToDisk(f)) {
        result.error = QStringLiteral("couldn't write the restored library to the disk");
        return result;
    }

    const QStringList suffixes{QString(), QStringLiteral("-wal"), QStringLiteral("-shm"), QStringLiteral("-journal")};
    const QDateTime stamp = (now.isValid() ? now : QDateTime::currentDateTimeUtc()).toUTC();
    const QString base = database + QStringLiteral(".before-restore-") + stamp.toString(QStringLiteral("yyyy-MM-dd-HHmmss"));
    QString aside = base;
    auto anyExists = [&](const QString &prefix) {
        return std::any_of(suffixes.cbegin(), suffixes.cend(),
                           [&](const QString &s) { return QFileInfo::exists(prefix + s); });
    };
    for (int n = 2; anyExists(aside); ++n)
        aside = base + QLatin1Char('-') + QString::number(n);

    QList<std::pair<QString, QString>> moved;
    bool movedDatabase = false;
    auto rollBackMoved = [&] {
        for (qsizetype i = moved.size() - 1; i >= 0; --i) {
            std::error_code ignored;
            std::filesystem::rename(QFileInfo(moved[i].second).filesystemFilePath(),
                                    QFileInfo(moved[i].first).filesystemFilePath(), ignored);
        }
    };
    for (const QString &suffix : suffixes) {
        const QString src = database + suffix;
        if (!QFileInfo::exists(src))
            continue;
        const QString dst = aside + suffix;
        std::error_code error;
        std::filesystem::rename(QFileInfo(src).filesystemFilePath(), QFileInfo(dst).filesystemFilePath(), error);
        if (error) {
            rollBackMoved();
            result.error = QStringLiteral("couldn't move the unopenable library aside: %1")
                               .arg(QString::fromStdString(error.message()));
            return result;
        }
        if (suffix.isEmpty())
            movedDatabase = true;
        moved.append({src, dst});
    }

    std::error_code error;
    std::filesystem::rename(QFileInfo(staged).filesystemFilePath(), QFileInfo(database).filesystemFilePath(), error);
    if (error) {
        rollBackMoved();
        result.error = QStringLiteral("couldn't replace the library: %1").arg(QString::fromStdString(error.message()));
        return result;
    }
    if (movedDatabase)
        result.movedAside = aside;
    syncFolder(QDir(libraryFolder).absolutePath());
    return result;
}

void discardRestore(const QString &libraryFolder)
{
    QDir(QDir(libraryFolder).filePath(kRestoreFolder)).removeRecursively();
}

QString backupLibraryId(Library &library, NoBackupId *problem)
{
    const auto failed = [problem](bool busy, const QString &error) {
        if (problem) {
            *problem = {busy ? QStringLiteral("another program is using the library. Try again in a moment.") : error + u'.',
                        busy};
        }
        return QString();
    };
    const Library::SettingRead stored = library.readSetting(kLibraryIdSetting);
    if (!stored.error.isEmpty())
        return failed(stored.busy, stored.error);   // a new id would cut the library off from its backups
    if (!stored.value.isEmpty())
        return stored.value;
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (const Library::WriteNow saved = library.setSetting(kLibraryIdSetting, id); !saved.ok())
        return failed(saved.busy(), saved.error);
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
    // Only this backup's own kind of name: an export (#352) may be staging in the same folder.
    static const QRegularExpression ownPartial(QStringLiteral(R"(^\d{4}-\d{2}-\d{2} \d{6}( \d+)?\.partial$)"));
    for (const QFileInfo &dir : root.entryInfoList({QStringLiteral("*") + kPartialSuffix}, QDir::Dirs | QDir::NoSymLinks)) {
        if (ownPartial.match(dir.fileName()).hasMatch())
            QDir(dir.absoluteFilePath()).removeRecursively();
    }
    removeAllPartialCopies(pool);

    StagedFolder staged(root.path(), now.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HHmmss")));
    if (!staged.error().isEmpty()) {
        result.error = staged.error();
        return result;
    }
    const QDir partial(staged.path());
    auto fail = [&](const QString &error) {
        result.error = error;
        return result;
    };
    auto stopped = [&] {
        result.cancelled = true;
        return result;
    };
    if (stop && *stop)
        return stopped();

    const DatabaseCopy database = copyDatabase(library.databasePath, partial.filePath(kDatabaseFile));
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
    if (!writeSynced(partial.filePath(kManifestFile), QJsonDocument(manifest).toJson()))
        return fail(QStringLiteral("couldn't write the backup's manifest"));
    const QString final = staged.publish();
    if (final.isEmpty())
        return fail(QStringLiteral("couldn't finish the backup in %1").arg(QDir::toNativeSeparators(root.path())));
    result.snapshot = final;
    result.cleanupBlockedBy = prune(root, library.libraryId, std::max(keep, 1), staged.name());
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

bool isBackup(const QString &folder)
{
    const QDir dir(folder);
    return QFileInfo::exists(dir.filePath(kDatabaseFile)) && QFileInfo::exists(dir.filePath(kManifestFile));
}

bool holdsBackups(const QString &folder)
{
    const QDir dir(folder);
    if (dir.dirName() == kBackupsFolder || QFileInfo::exists(dir.filePath(kLockFile)))
        return true;
    const QFileInfoList children = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    return std::any_of(children.cbegin(), children.cend(),
                       [](const QFileInfo &child) { return isBackup(child.absoluteFilePath()); });
}

bool inBackupsFolder(const QString &folder)
{
    return QFileInfo(folder).dir().dirName() == kBackupsFolder;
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

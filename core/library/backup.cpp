#include "library/backup.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QLockFile>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <chrono>
#include <optional>

namespace visualis {

namespace {

const QString kBackupsFolder = QStringLiteral("Visualis Backups");
const QString kPoolFolder = QStringLiteral("media");
const QString kDatabaseFile = QStringLiteral("library.sqlite");
const QString kManifestFile = QStringLiteral("manifest.json");
const QString kLockFile = QStringLiteral("backup.lock");
const QString kPartialSuffix = QStringLiteral(".partial");
constexpr int kManifestFormat = 1;

struct MediaFile {
    QString file;   // relative to media/
    qint64 size = 0;
};

// The library's media files, relative to media/: every regular file except those in a
// dot folder (.partial holds imports in progress) or reached through a link.
QList<MediaFile> mediaFiles(const QString &mediaFolder)
{
    QList<MediaFile> files;
    const QDir root(mediaFolder);
    QDirIterator it(mediaFolder, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        const QString file = root.relativeFilePath(info.absoluteFilePath());
        if (file.startsWith(u'.') || file.contains(QStringLiteral("/.")))
            continue;
        files << MediaFile{file, info.size()};
    }
    return files;
}

// Copies `source` to `target` through `target`.partial, so an interrupted copy never leaves a
// file at `target`. Returns empty or the reason it failed; empty too when `stop` stopped it,
// leaving nothing.
QString copyFile(const QString &source, const QString &target, const std::atomic_bool *stop)
{
    if (!QDir().mkpath(QFileInfo(target).absolutePath()))
        return QStringLiteral("couldn't create %1").arg(QFileInfo(target).absolutePath());
    const QString partial = target + kPartialSuffix;
    QFile::remove(partial);
    QFile in(source);
    if (!in.open(QIODevice::ReadOnly))
        return QStringLiteral("couldn't read %1: %2").arg(source, in.errorString());
    QFile out(partial);
    if (!out.open(QIODevice::WriteOnly))
        return QStringLiteral("couldn't write %1: %2").arg(partial, out.errorString());
    QByteArray chunk(1 << 20, Qt::Uninitialized);
    for (;;) {
        const qint64 n = in.read(chunk.data(), chunk.size());
        if (n < 0 || (n > 0 && out.write(chunk.constData(), n) != n)) {
            const QString why = n < 0 ? in.errorString() : out.errorString();
            out.close();
            QFile::remove(partial);
            return QStringLiteral("couldn't copy %1: %2").arg(source, why);
        }
        if (n == 0)
            break;
        if (stop && *stop) {
            out.close();
            QFile::remove(partial);
            return {};
        }
    }
    if (!out.flush()) {
        out.close();
        QFile::remove(partial);
        return QStringLiteral("couldn't copy %1: %2").arg(source, out.errorString());
    }
    out.close();
    QFile::remove(target);
    if (!QFile::rename(partial, target)) {
        QFile::remove(partial);
        return QStringLiteral("couldn't move %1 into place").arg(target);
    }
    return {};
}

// Writes a consistent copy of the database at `databasePath` to `target` with VACUUM INTO, on
// a read-only connection of its own: in WAL mode the library's writes go on meanwhile.
// Returns empty or the reason it failed.
QString copyDatabase(const QString &databasePath, const QString &target)
{
    const QString connection = QStringLiteral("backup-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString error;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(databasePath);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=5000"));
        if (!db.open()) {
            error = QStringLiteral("couldn't open the library: %1").arg(db.lastError().text());
        } else {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("VACUUM INTO ?"));
            q.addBindValue(target);
            if (!q.exec())
                error = QStringLiteral("couldn't copy the library: %1").arg(q.lastError().text());
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    return error;
}

struct CheckedCopy {
    QString error;
    int schemaVersion = 0;
};

// Reads back the copy, as a drive that fails as it fills or is pulled can leave a file that
// doesn't read back whole, and returns its schema version for the manifest.
CheckedCopy checkCopy(const QString &path)
{
    const QString connection = QStringLiteral("backup-check-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    CheckedCopy checked;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        QSqlQuery q(db);
        if (!db.open() || !q.exec(QStringLiteral("PRAGMA quick_check")) || !q.next() || q.value(0).toString() != u"ok") {
            checked.error = QStringLiteral("the copy of the library didn't read back whole");
        } else if (q.exec(QStringLiteral("PRAGMA user_version")) && q.next()) {
            checked.schemaVersion = q.value(0).toInt();
        }
        q = QSqlQuery();
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    return checked;
}

struct Manifest {
    QDateTime created;
    QStringList media;   // relative to the shared media folder
};

// A backup's manifest, or nothing when `snapshot` isn't a complete backup.
std::optional<Manifest> readManifest(const QString &snapshot)
{
    if (!QFileInfo(QDir(snapshot).filePath(kDatabaseFile)).isFile())
        return std::nullopt;
    QFile f(QDir(snapshot).filePath(kManifestFile));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    Manifest m;
    m.created = QDateTime::fromString(o.value(QStringLiteral("created")).toString(), Qt::ISODate);
    if (o.value(QStringLiteral("format")).toInt() != kManifestFormat || !m.created.isValid())
        return std::nullopt;
    for (const QJsonValue &v : o.value(QStringLiteral("media")).toArray())
        m.media << v.toObject().value(QStringLiteral("file")).toString();
    return m;
}

// The complete backups in the "Visualis Backups" folder `root`, newest first.
QList<BackupEntry> backupsIn(const QDir &root)
{
    QList<BackupEntry> entries;
    for (const QFileInfo &dir : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (dir.fileName() == kPoolFolder)
            continue;
        if (const std::optional<Manifest> m = readManifest(dir.absoluteFilePath()))
            entries << BackupEntry{dir.absoluteFilePath(), m->created};
    }
    std::sort(entries.begin(), entries.end(), [](const BackupEntry &a, const BackupEntry &b) {
        return a.created > b.created;
    });
    return entries;
}

// Removes all but the newest `keep` backups, then the shared media files no remaining backup
// lists. Runs only after a backup succeeded, so a failing drive never loses the old ones.
void prune(const QDir &root, int keep)
{
    const QList<BackupEntry> entries = backupsIn(root);
    QSet<QString> needed;
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (i >= keep) {
            QDir(entries[i].path).removeRecursively();
            continue;
        }
        if (const std::optional<Manifest> m = readManifest(entries[i].path)) {
            for (const QString &file : m->media)
                needed.insert(file);
        }
    }
    const QDir pool(root.filePath(kPoolFolder));
    QDirIterator it(pool.path(), QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (!needed.contains(pool.relativeFilePath(path)))
            QFile::remove(path);
    }
}

bool writeJson(const QString &path, const QJsonObject &object)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(object).toJson()) >= 0 && f.commit();
}

} // namespace

BackupResult backUpLibrary(const QString &databasePath, const QString &mediaFolder, const QString &backupFolder,
                           int keep, const QDateTime &now, const std::atomic_bool *stop)
{
    BackupResult result;
    // Never created: an unplugged drive's path would put the backup on the Mac's own disk.
    if (!QFileInfo(backupFolder).isDir()) {
        result.error = QStringLiteral("the backup folder %1 isn't there. If it's on a drive, plug the drive in.")
                           .arg(QDir::toNativeSeparators(backupFolder));
        return result;
    }
    const QDir root(QDir(backupFolder).filePath(kBackupsFolder));
    if (!QDir().mkpath(root.path())) {
        result.error = QStringLiteral("couldn't create %1").arg(root.path());
        return result;
    }
    // Held for the whole backup: another one into this folder (another library, or another Mac
    // on a synced folder) would remove this one's parts as left behind. A crashed one's lock is
    // taken over.
    QLockFile lock(root.filePath(kLockFile));
    if (!lock.tryLock(0)) {
        result.error = QStringLiteral("another backup into %1 is running. Try again when it's done.")
                           .arg(QDir::toNativeSeparators(backupFolder));
        return result;
    }
    // What a backup cut short left behind (the Mac slept, the drive was pulled).
    for (const QFileInfo &dir : root.entryInfoList({QStringLiteral("*") + kPartialSuffix}, QDir::Dirs | QDir::NoSymLinks))
        QDir(dir.absoluteFilePath()).removeRecursively();
    const QString stamp = now.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HHmmss"));
    QString name = stamp;
    for (int n = 2; QFileInfo::exists(root.filePath(name)); ++n)
        name = stamp + QStringLiteral(" %1").arg(n);
    const QString partial = root.filePath(name + kPartialSuffix);
    QDir().mkpath(partial);
    auto fail = [&](const QString &error) {
        QDir(partial).removeRecursively();
        result.error = error;
        return result;
    };
    auto stopped = [&] {
        if (!stop || !*stop)
            return false;
        QDir(partial).removeRecursively();
        result.cancelled = true;
        return true;
    };
    if (stopped())
        return result;

    const QString database = QDir(partial).filePath(kDatabaseFile);
    if (QString e = copyDatabase(databasePath, database); !e.isEmpty())
        return fail(e);
    const CheckedCopy checked = checkCopy(database);
    if (!checked.error.isEmpty())
        return fail(checked.error);

    // A file of the same name and size is the same file: names are content hashes.
    const QList<MediaFile> media = mediaFiles(mediaFolder);
    auto inPool = [&](const MediaFile &m) {
        const QFileInfo target(root.filePath(kPoolFolder + u'/' + m.file));
        return target.isFile() && target.size() == m.size;
    };
    qint64 needed = 0;
    for (const MediaFile &m : media)
        needed += inPool(m) ? 0 : m.size;
    if (const qint64 free = QStorageInfo(root.path()).bytesAvailable(); free >= 0 && needed > free) {
        const QLocale locale;
        return fail(QStringLiteral("there isn't room in %1: the media needs %2 and %3 is free.")
                        .arg(QDir::toNativeSeparators(backupFolder), locale.formattedDataSize(needed),
                             locale.formattedDataSize(free)));
    }

    QJsonArray manifestMedia;
    for (const MediaFile &m : media) {
        const QString target = root.filePath(kPoolFolder + u'/' + m.file);
        if (!inPool(m)) {
            if (QString e = copyFile(QDir(mediaFolder).filePath(m.file), target, stop); !e.isEmpty())
                return fail(e);
            if (stopped())
                return result;
            ++result.filesCopied;
        }
        manifestMedia.append(QJsonObject{{QStringLiteral("file"), m.file}, {QStringLiteral("size"), m.size}});
    }
    const QJsonObject manifest{
        {QStringLiteral("format"), kManifestFormat},
        {QStringLiteral("created"), now.toUTC().toString(Qt::ISODate)},
        {QStringLiteral("schemaVersion"), checked.schemaVersion},
        {QStringLiteral("media"), manifestMedia},
    };
    if (!writeJson(QDir(partial).filePath(kManifestFile), manifest))
        return fail(QStringLiteral("couldn't write the backup's manifest"));
    const QString final = root.filePath(name);
    if (!QDir().rename(partial, final))
        return fail(QStringLiteral("couldn't finish the backup in %1").arg(root.path()));
    result.snapshot = final;
    prune(root, std::max(keep, 1));
    return result;
}

QList<BackupEntry> listBackups(const QString &backupFolder)
{
    return backupsIn(QDir(QDir(backupFolder).filePath(kBackupsFolder)));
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

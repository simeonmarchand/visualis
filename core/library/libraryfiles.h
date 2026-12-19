#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QSqlError>
#include <QString>
#include <QUuid>

#include <atomic>
#include <functional>

namespace visualis {

// The file steps that backups (backup.h) and exports (libraryexport.h) share.

struct MediaFile {
    QString file;   // relative to media/
    qint64 size = 0;
};

// The hash in a media file's or thumbnail's name.
QString hashOf(const QString &file);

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
DatabaseCopy copyDatabase(const QString &databasePath, const QString &target);

// Whether the shared folder `pool` already has `m`. Names are content hashes, so a file with the
// same name and size is the same file.
bool inPool(const QString &pool, const MediaFile &m);

bool writeSynced(const QString &path, const QByteArray &bytes);

// Waits until the entries of `folder` (a file renamed into it, say) are on the disk, as
// syncToDisk does for a file's data. A volunteer may pull the drive as soon as "Backed up" shows.
// Best effort, as SQLite treats it: some filesystems (FUSE, some cloud folders) can't sync a
// folder, and failing every backup there would be worse.
void syncFolder(const QString &folder);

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
                    const std::atomic_bool *stop, const std::function<bool(const MediaFile &, const QString &)> &failed);

// Why `needed` bytes of media don't fit on the disk of `folder`. Empty when they fit or the
// disk's free space can't be read.
QString roomError(qint64 needed, const QString &folder);

} // namespace visualis

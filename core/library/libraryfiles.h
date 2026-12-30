#pragma once

#include <QList>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QString>
#include <QUuid>

#include <atomic>
#include <functional>

namespace visualis {

// The file steps that backups (backup.h) and exports (libraryexport.h) share. The media download uses
// some of them.

// Lowers the calling thread's disk priority so the outputs' video reads go first on a shared
// disk. Backup and export workers call it. Time Machine does the same (#350).
void yieldDiskToOthers();

struct MediaFile {
    QString file;   // relative to media/
    qint64 size = 0;
};

// The hash in a media file's or thumbnail's name.
QString hashOf(const QString &file);

// Whether `file`, relative to media/, is a name Visualis gives a media file or a thumbnail.
bool isMediaName(const QString &file);

// The library's media files, as paths relative to media/. It matches only the names Visualis
// gives them, such as "ab/<hash>.ext" and "thumbs/<hash>.jpg". removeUnusedMediaFiles matches the
// same names. It skips imports in progress in .partial, links, and anything else in the folder.
QList<MediaFile> mediaFiles(const QString &mediaFolder);

// Opens the database at `path` on its own connection, runs `use` on it and closes it. Returns
// an empty string on success, or the reason it failed.
template <typename Use>
QString withConnection(const QString &path, const QString &options, Use use)
{
    const QString name = QStringLiteral("libraryfiles-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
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
// own read-only connection. In WAL mode the library can keep writing while it runs. Then checks
// that the copy is a complete database and returns its schema version for the manifest. When this
// returns, a `durable` copy is on the disk, not only in the OS's cache. A copy that is read once
// and thrown away doesn't need to be durable.
enum class Durable { No, Yes };
DatabaseCopy copyDatabase(const QString &databasePath, const QString &target, Durable durable = Durable::Yes);

// Whether the shared folder `pool` already has `m`. Names are content hashes, so a file with the
// same name and size is the same file.
bool inPool(const QString &pool, const MediaFile &m);

bool writeSynced(const QString &path, const QByteArray &bytes);

// Waits until the entries of `folder`, such as a file just renamed into it, are on the disk, as
// syncToDisk does for a file's data. A volunteer may pull the drive as soon as "Backed up" shows.
// This is best effort, as in SQLite. Some filesystems, such as FUSE and some cloud folders, can't
// sync a folder, and failing every backup there would be worse.
void syncFolder(const QString &folder);

struct MediaCopy {
    bool cancelled = false;
    int copied = 0;
};

// Copies from folder `from` the files of `media` that folder `to` doesn't have yet. As in an
// import into a library, each file goes through the .partial folder of `to` and is synced to
// disk. So are the folders it is copied into. See mediafiles.h. With `verify`, a copy whose
// content doesn't match the hash in its name fails. A thumbnail is named by its video's hash,
// so it isn't checked. When a file fails, the copy calls `failed` with the file, the reason, and
// whether the source failed (missing, unreadable, or not matching its hash) rather than the copy's
// writing. `failed` returns whether to go on.
MediaCopy copyMedia(const QList<MediaFile> &media, const QString &from, const QString &to, bool verify,
                    const std::atomic_bool *stop,
                    const std::function<bool(const MediaFile &, const QString &error, bool sourceFailed)> &failed);

// Why `needed` bytes of media don't fit on the disk of `folder`. Empty when they fit or the
// disk's free space can't be read.
QString roomError(qint64 needed, const QString &folder);

// A folder written as "<name>.partial" and renamed to <name> once it's whole, so nothing takes a
// half-written backup or export for a finished one. The partial folder is removed unless
// publish() succeeds, so an early return leaves nothing behind.
class StagedFolder
{
public:
    // Creates "<parent>/<name>.partial". Fails if `parent` doesn't exist. The name is `stamp`, or
    // "<stamp> 2" and so on when that name, or its partial folder, is taken.
    StagedFolder(const QString &parent, const QString &stamp);
    ~StagedFolder();
    StagedFolder(const StagedFolder &) = delete;
    StagedFolder &operator=(const StagedFolder &) = delete;

    // Why the partial folder couldn't be created, for the operator. Empty when it was created.
    QString error() const { return m_error; }
    QString name() const { return m_name; }
    QString path() const { return m_partial; }   // the partial folder, absolute
    // Syncs the folder to the disk, renames it to its name, and syncs the parent. Returns the
    // published folder's absolute path, or empty when the rename failed.
    QString publish();

private:
    QString m_parent;
    QString m_name;
    QString m_partial;
    QString m_error;
    bool m_published = false;
};

// `title` as a file name without its suffix. Characters that macOS, Windows or Linux won't accept
// are replaced, a name Windows keeps for a device (CON, NUL, COM1, CONIN$…) gets "_", and the result is at
// most 120 UTF-8 bytes, cut between characters, never inside one.
QString fileNameStem(const QString &title);

// Returns `stem` + `suffix`, or the first of "stem (2)suffix", "stem (3)suffix" and so on that `taken`
// returns false for. A stem from fileNameStem leaves room for the number.
QString freeFileName(const QString &stem, const QString &suffix, const std::function<bool(const QString &name)> &taken);

// Writes the files of one export folder, such as songs or services, each named after its item's
// title with `suffix`. A title used twice gets " (2)", ignoring case and Unicode form, as APFS
// does. A file already in the folder is never replaced: its name gets " (n)" too. The folder is
// created with the first file, but the folder it's in has to exist.
class FolderWriter
{
public:
    FolderWriter(const QString &folder, const QString &suffix) : m_folder(folder), m_suffix(suffix) {}

    struct Written {
        QString name;    // the file's name; empty when it wasn't written
        QString error;   // why not, for the operator
    };
    // Writes `json` whole or not at all.
    Written write(const QString &title, const QByteArray &json);

private:
    QString m_folder;
    QString m_suffix;
    QSet<QString> m_used;   // NFC, case-folded
};

} // namespace visualis

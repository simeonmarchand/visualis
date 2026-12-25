#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <atomic>

namespace visualis {

class Library;

// Library backups to a folder the church chooses (#350, plan 5.9). Inside that folder,
// "Visualis Backups" holds:
//   media/…              every backed-up media file, at its path in the library's media/. All
//                        backups share these files, and each is copied once because its name
//                        is its hash.
//   <yyyy-MM-dd HHmmss>/ one backup, holding library.sqlite and manifest.json. The manifest
//                        lists the media files the backup needs from media/ and names the
//                        library it came from.
// Restoring (#351) stages a backup's library.sqlite beside the library, copies the files its
// manifest lists into the library's media/, then swaps the database in. See stageRestore.

struct BackupSource {
    QString databasePath;
    QString mediaFolder;
    QString libraryId;   // backupLibraryId(); a folder may hold backups of several libraries
    // A restore (#351) made this backup of the library as it was just before, so the restore can
    // be undone.
    bool beforeRestore = false;
};

struct BackupResult {
    QString error;        // for the operator; empty on success
    bool cancelled = false;
    QString snapshot;     // the new backup's folder, absolute; empty unless ok()
    int filesCopied = 0;  // media files that weren't in the backup folder yet
    // A backup folder whose manifest can't be read, so shared media wasn't cleaned up; empty
    // when it was.
    QString cleanupBlockedBy;
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// Why backupLibraryId gave no id.
struct NoBackupId {
    QString why;         // worded to end a sentence that the operator reads
    bool busy = false;   // another program had locked the library, so a later try may work
};
// The id that files this library's backups. The first call makes it and saves it in the
// library's settings. The id is stored in the database, so a restored library continues the same
// backups. Empty when it couldn't be read or saved, and `problem` then says why.
QString backupLibraryId(Library &library, NoBackupId *problem = nullptr);

// Backs up `library` into `backupFolder`, then keeps only its newest `keep` backups. Reads the
// database through its own connection, so the library stays open and writable meanwhile. Writes
// everything to the disk before it reports success. Safe to call from any thread.
BackupResult backUpLibrary(const BackupSource &library, const QString &backupFolder, int keep, const QDateTime &now,
                           const std::atomic_bool *stop = nullptr);

struct BackupEntry {
    QString path;        // the backup's folder, absolute
    QDateTime created;   // UTC
    QString libraryId;
    bool beforeRestore = false;   // see BackupSource
};

// The complete backups of every library in `backupFolder`, newest first. Every library counts,
// because a second Mac restores another library's backup. A folder without a readable manifest
// doesn't count, because it is a backup in progress or something Visualis didn't write.
QList<BackupEntry> listBackups(const QString &backupFolder);
// Only the backups of library `libraryId`. The tests use it.
QList<BackupEntry> listBackups(const QString &backupFolder, const QString &libraryId);
// Whether `folder` holds one backup, a database and its manifest, rather than a library. A
// backup's database is never opened as the library, because that would change the backup.
bool isBackup(const QString &folder);
// Whether `folder` is the folder that holds a backup folder's backups ("Visualis Backups"), even
// before its first backup finishes. A library is never created in it.
bool holdsBackups(const QString &folder);
// Whether `folder` is inside the folder that holds the backups ("Visualis Backups"), as a backup
// is, finished or not. A backup still being made has a database but no manifest yet.
bool inBackupsFolder(const QString &folder);

// What a library holds, as the restore's confirmation shows it (#351).
struct LibraryCounts {
    int songs = 0;
    int services = 0;
    int media = 0;
    int presentations = 0;
};
LibraryCounts countLibrary(Library &library);

struct BackupSummary {
    QString error;   // why it can't be restored, for the operator; empty when it can
    QDateTime created;   // UTC
    QString libraryId;
    bool beforeRestore = false;
    int schemaVersion = 0;
    LibraryCounts counts;
    int missingMedia = 0;   // files the manifest lists that the shared media folder lacks
    bool ok() const { return error.isEmpty(); }
};

// Reads the backup in folder `backup`, a BackupEntry's path, for the restore's confirmation.
// Refuses a backup that a newer Visualis made. Reads the database read-only and changes
// nothing. Safe to call from any thread.
BackupSummary inspectBackup(const QString &backup);

struct RestoreResult {
    QString error;   // for the operator; empty on success
    bool cancelled = false;
    int mediaCopied = 0;    // files copied into the library's media folder
    int mediaMissing = 0;   // files the manifest lists that were missing or damaged in the backup folder
    LibraryCounts counts;   // what the restored library holds
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// The first step of restoring `backup` into the library in `libraryFolder`. The library stays
// open during this step. Copies the backup's database into the library's restore.partial
// folder, migrates it to this schema and checks it. When `saveCurrentMedia` is true, copies the
// library's own new media into the backup folder, so finishRestore's backup has little to copy;
// pass false when restoring over an unopenable library (#536), which skips the pre-restore
// backup. Then copies the media that the backup's manifest lists into the library's media folder
// by hash, so the media works at whatever path the library has on this Mac. Holds the backup
// folder's lock, so a backup's cleanup can't remove media while this step reads it. Media that a
// failed restore copied stays until the library next opens and removes the files that no row
// uses. Safe to call from any thread.
RestoreResult stageRestore(const QString &backup, const QString &libraryFolder,
                           const std::atomic_bool *stop = nullptr, bool saveCurrentMedia = true);

struct FinishResult {
    BackupResult before;   // the library as it was, backed up first: restoring it undoes this
    // When restoring over an unopenable library (#536), the path where the old library.sqlite
    // was moved aside instead of backed up; empty on normal restores.
    QString movedAside;
    QString error;         // for the operator; empty when the backup was restored
    bool ok() const { return error.isEmpty(); }
};

// The last step, with the library in `libraryFolder` closed. Backs the library up into
// `backupFolder` as library `libraryId`, marked as made before a restore, then replaces its
// database with the staged one. The replacement is one rename, so a crash leaves either database
// whole. On failure, the library stays as it was. Removes what stageRestore staged whether it
// succeeds or fails. Safe to call from any thread.
FinishResult finishRestore(const QString &libraryFolder, const QString &libraryId, const QString &backupFolder,
                           int keep, const QDateTime &now);
// Same as finishRestore for a library that couldn't be opened (#536). Because the existing
// database can't be backed up, it renames library.sqlite (and any -wal/-shm/-journal sidecars)
// aside to library.sqlite.before-restore-<timestamp> before moving the staged database into place.
FinishResult finishRestoreUnopenable(const QString &libraryFolder, const QDateTime &now);
// Removes what stageRestore staged when the restore won't finish.
void discardRestore(const QString &libraryFolder);

enum class BackupSchedule { Off, Daily, Weekly };

// Whether a scheduled backup is due, given the newest backup's time. The time is invalid when
// there is no backup. The Mac may be off at any fixed hour, so a backup is due once enough time
// has passed, and Visualis checks while it runs. A few hours of slack let this Sunday's session
// back up even when it starts a little earlier than last week's.
bool backupDue(BackupSchedule schedule, const QDateTime &last, const QDateTime &now);

} // namespace visualis

#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <atomic>

namespace visualis {

// Library backups to a folder the church chooses (#350, plan 5.9). Inside that folder, in
// "Visualis Backups":
//   media/…              every backed-up media file, at its path in the library's media/,
//                        shared by all backups: a file is copied once (it's named by its hash)
//   <yyyy-MM-dd HHmmss>/ one backup: library.sqlite and manifest.json, which lists the media
//                        files it needs from media/
// Restoring (#351) copies a backup's library.sqlite and the files its manifest lists into a
// new library folder.

struct BackupResult {
    QString error;        // for the operator; empty on success
    bool cancelled = false;
    QString snapshot;     // the new backup's folder, absolute; empty unless ok()
    int filesCopied = 0;  // media files that weren't in the backup folder yet
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// Backs up the library at `databasePath` and `mediaFolder` into `backupFolder`, then keeps only
// the newest `keep` backups. Reads the database through its own connection, so the library
// stays open and writable meanwhile. Safe to call from any thread.
BackupResult backUpLibrary(const QString &databasePath, const QString &mediaFolder, const QString &backupFolder,
                           int keep, const QDateTime &now, const std::atomic_bool *stop = nullptr);

struct BackupEntry {
    QString path;        // the backup's folder, absolute
    QDateTime created;   // UTC
};

// The complete backups in `backupFolder`, newest first. A folder without a readable manifest
// isn't one: a backup in progress, or something Visualis didn't write.
QList<BackupEntry> listBackups(const QString &backupFolder);

enum class BackupSchedule { Off, Daily, Weekly };

// Whether a scheduled backup is due, given the newest backup's time (invalid when there's none).
// The Mac may be off at any set hour, so it's due once enough time has passed, checked while
// Visualis runs. A few hours' slack lets this Sunday's session back up even when it starts a
// little earlier than last week's.
bool backupDue(BackupSchedule schedule, const QDateTime &last, const QDateTime &now);

} // namespace visualis

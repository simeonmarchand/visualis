#pragma once

#include "media/mediaasset.h"

#include <QByteArrayView>
#include <QFile>
#include <QSet>
#include <QString>
#include <atomic>
#include <chrono>
#include <optional>

namespace visualis {

// The files of the library's media/ folder (plan 5.9, #97). A file is stored under its
// SHA-256, as "ab/abcdef….ext". Importing is two steps. A worker copies into .partial/
// (copyToPartial). Then the one thread that writes the library publishes the copy into place
// (publishPartial) and saves its row, so deciding what may be deleted happens in one place.

// The kind a file's name says it is, or nothing if it's neither an image nor a video
// Visualis can show. Probing confirms it.
std::optional<MediaAsset::Kind> mediaKindFor(const QString &fileName);

// Whether `path` is a placeholder for a file whose content is only in iCloud, or in another cloud folder
// that marks its files the same way. Reading a placeholder downloads the file first. Always false on
// systems other than macOS.
bool notDownloaded(const QString &path);

// Why reading `path` could block past any cancel, in words for the operator, or empty when it
// can't (#115). Opening a FIFO, or anything else that isn't a regular file, blocks until
// something writes to it. Reading a file that's in iCloud and not downloaded waits on the
// network. A missing file returns empty: opening it fails at once.
QString readWouldBlock(const QString &path);

// Reads `path` to its end and drops the bytes, which makes macOS download a placeholder (#620). Returns
// false when the file can't be read or `stop` was set. `stop` is checked between chunks, so it can't end a
// read that waits for the network. Call it only on a thread that nothing waits for.
bool readThrough(const QString &path, const std::atomic_bool &stop);

struct PartialCopy {
    QString hash;        // SHA-256 of what was copied, lower-case hex
    QString extension;   // the source's, lower case, or empty
    QString path;        // absolute: media/.partial/<uuid>[.ext]
    bool cancelled = false;
    QString error;       // for the operator; empty on success
    // The error came from the source (missing, unreadable, too large), not from writing the copy.
    bool sourceFailed = false;
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// Copies `source` into media/.partial/, hashing as it copies so the file is read once. The
// copy keeps the source's extension, since media frameworks choose a reader by it. `stop` is
// checked between chunks, and a stopped or failed copy removes its file. Files over `maxBytes`
// are refused before anything is copied. Safe to call from any thread.
PartialCopy copyToPartial(const QString &source, const QString &mediaFolder, qint64 maxBytes,
                          const std::atomic_bool *stop = nullptr);

// Writes `bytes` into media/.partial/ with `extension`, which is lower case with no dot.
// Visualis made the bytes itself, such as a deck's slide image (#343). Like copyToPartial, it
// creates a new file, syncs it to disk, and removes it if writing fails. Safe to call from any
// thread.
PartialCopy writeToPartial(QByteArrayView bytes, const QString &mediaFolder, const QString &extension);

// Waits until the data of `file` is on the disk rather than only in the OS's cache (#113). On
// macOS it uses F_FULLFSYNC, which also flushes the drive's own cache. `file` must be open.
bool syncToDisk(QFile &file);

struct FileHash {
    QString hash;        // SHA-256, lower-case hex; empty unless ok()
    bool cancelled = false;
    QString error;       // for the operator; empty on success
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// The SHA-256 of a file, read in chunks with `stop` checked between them, as copyToPartial
// does. Safe to call from any thread.
FileHash hashFile(const QString &path, const std::atomic_bool *stop = nullptr);

// media/.partial/ as an absolute path, created if `create`; empty if it's missing or isn't the
// library's own folder (a link elsewhere). `create` also makes the media folder, but not the folder
// it's in, which can be on a drive that's gone. Copies are staged there, inside media/, so
// publishing is a rename on one filesystem.
QString partialFolder(const QString &mediaFolder, bool create);

// A new, unique path in media/.partial/ ending in `suffix` (e.g. ".jpg"), for a file that's
// published later.
QString newPartialPath(const QString &mediaFolder, const QString &suffix);

// Where a hash's file goes, relative to media/: "ab/<hash>.<ext>".
QString mediaFileFor(const QString &hash, const QString &extension);
// Where its thumbnail goes, relative to media/.
QString thumbnailFile(const QString &hash);
// Returns the absolute path of the thumbnail for content `hash` in `mediaFolder`, built with
// containedPath. Returns empty when the hash isn't valid or the path would resolve outside the
// folder. The file may not exist.
QString thumbnailPath(const QString &mediaFolder, const QString &hash);

// Whether `hash` is a SHA-256 in lower-case hex, and `file` is exactly the relative path
// mediaFileFor() gives for it. Anything else in the database ("../..", an absolute path) is
// never joined to the media folder.
bool isValidHash(const QString &hash);
bool isValidMediaFile(const QString &file, const QString &hash);

// The absolute path of `relative` (already validated) inside the media folder, or empty when
// it would resolve outside it: when the folder it's in, or the file itself, is a symbolic link.
// The media folder itself may be a link (to an external drive, say).
QString containedPath(const QString &mediaFolder, const QString &relative);

struct Publish {
    bool existed = false;   // the same content was already in place; the partial was dropped
    QString error;          // empty on success
    bool ok() const { return error.isEmpty(); }
};

// Moves a partial copy to `relative` (validated) in the media folder, by a rename that never
// falls back to copying: one across volumes fails instead. When a file is already
// there of the same size, it's the same content (the name is the hash). That's another import
// winning a race, or a file left by a crash. The partial is then dropped and `existed` is set.
Publish publishPartial(const QString &partialPath, const QString &mediaFolder, const QString &relative);

// Removes partial copies not written to for `olderThan`: those a crash left. A copy in
// progress, by this or another Visualis, is written to every few milliseconds.
void removeStalePartialCopies(const QString &mediaFolder, std::chrono::seconds olderThan);

// Removes every partial copy, whatever its timestamp. Call it only while holding a lock, so no
// other process is writing partial copies at the same time (#545).
void removeAllPartialCopies(const QString &mediaFolder);

// Removes published files and thumbnails whose hash isn't in `inUse` (every row's content
// hash): those a crash left between publishing a copy and saving its row (#114). Only names
// Visualis gives files are touched ("ab/<hash>[.ext]", "thumbs/<hash>.jpg"). Links, and
// anything a link points at, are left alone, as is everything else in the folder. The caller
// must pass every hash in the library: a missing one deletes that asset's file.
void removeUnusedMediaFiles(const QString &mediaFolder, const QSet<QString> &inUse);

} // namespace visualis

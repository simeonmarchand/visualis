#pragma once

#include "media/mediaasset.h"
#include "media/mediafiles.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <atomic>
#include <functional>
#include <optional>

namespace visualis {

// Turns a media asset id into a file to show, and says what's wrong when it can't (#98).
// GLOSSARY.md "Media snapshot", "Media check", "Media verification".

enum class MediaStatus {
    Ok,
    UnknownId,      // no such asset in the library
    InvalidPath,    // its row's file isn't its hash's, or resolves outside the media folder
    Missing,        // no file there, an empty one, not a regular file, or (verifying) unreadable
    HashMismatch,   // verification only: the file isn't what was imported
    Undecodable,    // verification only: the file can't be decoded
    Stopped,        // verification only: the stop flag ended it before it finished
    // The file is in iCloud and not on this Mac (#631). The app's MediaDownload finds these three states.
    // checkMedia never returns them, because showing such a file waits for its download.
    NotDownloaded,       // it will be downloaded, or is downloading
    DownloadFailed,      // the last try to download it failed
    NoSpaceToDownload,   // the disk is too full to download it
};

// Returns whether the state is one of the last three, which mean the file is in iCloud and not on this Mac.
bool isInCloud(MediaStatus status);

// Returns what to tell the operator about the files in one of those states. It names three files and counts
// the rest. It is empty for any other state, and when there are no files.
QString inCloudMessage(MediaStatus status, const QStringList &names);

// The library's assets and media folder as a value, safe to read on any thread. It never
// touches the library's database.
struct MediaSnapshot {
    QString folder;   // the library's media/ folder, absolute
    QHash<QUuid, MediaAsset> assets;
    // Lists the files known to be in iCloud and not on this Mac, by content hash (#631). MediaDownload keeps
    // this current. It is empty when the library isn't in iCloud.
    QHash<QString, MediaStatus> inCloud;

    // Returns the asset's state in `inCloud`, or Ok when the asset isn't listed.
    MediaStatus downloadState(const QUuid &id) const;
};

MediaSnapshot snapshotOf(const QString &folder, const QList<MediaAsset> &assets);

// What a verification found about the file, so an unchanged file needn't be hashed again.
struct KnownGood {
    qint64 size = -1;
    QDateTime modified;   // UTC

    bool operator==(const KnownGood &) const = default;
};

struct MediaCheck {
    MediaStatus status = MediaStatus::UnknownId;
    QString path;   // absolute, set whenever the file is there (even when it's damaged)
    MediaAsset::Kind kind = MediaAsset::Kind::Image;
    MediaAsset::AtEnd atEnd = MediaAsset::AtEnd::Loop;   // the asset's (#495), whenever it's known
    MediaAsset::Scaling scaling = MediaAsset::Scaling::Default;   // likewise (#420)
    qint64 stillMs = 0;   // likewise (#574)
    QSize size;   // the picture's or video's, turned as it's shown; likewise, and empty when the import couldn't tell
    QString message;   // for the operator; empty when Ok
    std::optional<KnownGood> verified;   // verifyMedia, when Ok
    QString name;   // the file's name when it was imported, whenever the asset is known

    bool ok() const { return status == MediaStatus::Ok; }
};

// Whether a file decodes: empty when it does, else why not, for the operator. probeMedia in
// the app; a fake in tests.
using MediaDecode = std::function<QString(const QString &path, MediaAsset::Kind kind)>;
// checkMedia bound to wherever the snapshot comes from (MediaLibrary in the app).
using MediaCheckFn = std::function<MediaCheck(const QUuid &id)>;

// Returns the asset's thumbnail file in the snapshot's media folder, found with thumbnailPath from
// mediafiles.h. Returns empty when the id is unknown or the thumbnail file doesn't exist. All code
// that shows a thumbnail uses this lookup.
QString thumbnailPath(const MediaSnapshot &snapshot, const QUuid &id);

// The quick check, for show time: the id is known, its path is valid and inside the media
// folder, and a non-empty regular file is there. One stat: no hashing, no decoding.
MediaCheck checkMedia(const MediaSnapshot &snapshot, const QUuid &id);

// Returns `check` with the asset's newest state from `snapshot.inCloud`, when `check` found the file on this Mac
// or in iCloud. A file that is missing or damaged keeps its state.
MediaCheck withDownloadState(MediaCheck check, const MediaSnapshot &snapshot, const QUuid &id);

// Tells whether a file is a placeholder. It is notDownloaded in the app and a fake in tests.
using NeedsDownload = std::function<bool(const QString &path)>;

// The full check, for preflight: the quick check, then a rehash and `decode`. Given the
// record a previous verification returned for this asset (`knownGood`), a file of the same
// size and modification time isn't hashed again; it's still checked for and decoded. `stop`
// is checked between chunks of the hash. A file that `needsDownload` is never read, because that
// would wait for the network. It gets NotDownloaded, and withDownloadState adds detail. This is safe on any thread.
MediaCheck verifyMedia(const MediaSnapshot &snapshot, const QUuid &id, const MediaDecode &decode,
                       const std::atomic_bool *stop = nullptr, const std::optional<KnownGood> &knownGood = std::nullopt,
                       const NeedsDownload &needsDownload = notDownloaded);

} // namespace visualis

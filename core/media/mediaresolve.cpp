#include "media/mediaresolve.h"

#include "live/wordlist.h"

#include <QFileInfo>
#include <QTimeZone>

namespace visualis {

MediaSnapshot snapshotOf(const QString &folder, const QList<MediaAsset> &assets)
{
    MediaSnapshot out{folder, {}, {}};
    out.assets.reserve(assets.size());
    for (const MediaAsset &a : assets)
        out.assets.insert(a.id, a);
    return out;
}

bool isInCloud(MediaStatus status)
{
    return status == MediaStatus::NotDownloaded || status == MediaStatus::DownloadFailed
        || status == MediaStatus::NoSpaceToDownload;
}

QString inCloudMessage(MediaStatus status, const QStringList &names)
{
    if (names.isEmpty() || !isInCloud(status))
        return {};
    constexpr qsizetype kNamed = 3;
    QStringList quoted;   // a name can have commas in it
    for (const QString &name : names)
        quoted << QStringLiteral("\"%1\"").arg(name);
    const bool one = names.size() == 1;
    const QString who = firstInWords(quoted, kNamed);
    if (status == MediaStatus::NotDownloaded) {
        return one ? who + QStringLiteral(" is still in iCloud. Visualis downloads it before the date of a service that "
                                          "uses it, or when you pick it.")
                   : QStringLiteral("%1 files are still in iCloud: ").arg(names.size()) + who
                         + QStringLiteral(". Visualis downloads them before the date of a service that uses them, or when "
                                          "you pick them.");
    }
    const QString failed = one ? who + QStringLiteral(" couldn't be downloaded from iCloud. ")
                               : QStringLiteral("%1 files couldn't be downloaded from iCloud: ").arg(names.size()) + who
                                     + QStringLiteral(". ");
    return failed + (status == MediaStatus::DownloadFailed ? QStringLiteral("Check the internet connection.")
                                                           : QStringLiteral("There isn't enough free space on this Mac."));
}

MediaStatus MediaSnapshot::downloadState(const QUuid &id) const
{
    if (inCloud.isEmpty())
        return MediaStatus::Ok;
    const auto asset = assets.constFind(id);
    return asset == assets.constEnd() ? MediaStatus::Ok : inCloud.value(asset->contentHash, MediaStatus::Ok);
}

QString thumbnailPath(const MediaSnapshot &snapshot, const QUuid &id)
{
    const auto found = snapshot.assets.constFind(id);
    if (found == snapshot.assets.constEnd())
        return {};
    const QString path = thumbnailPath(snapshot.folder, found->contentHash);
    return !path.isEmpty() && QFileInfo(path).isFile() ? path : QString();
}

MediaCheck checkMedia(const MediaSnapshot &snapshot, const QUuid &id)
{
    MediaCheck out;
    const auto found = snapshot.assets.constFind(id);
    if (found == snapshot.assets.constEnd()) {
        out.message = QStringLiteral("This media is no longer in the library.");
        return out;
    }
    const MediaAsset &asset = *found;
    out.name = asset.originalName;
    out.kind = asset.kind;
    out.atEnd = asset.atEnd;
    out.scaling = asset.scaling;
    out.stillMs = asset.stillMs;
    out.size = QSize(asset.width, asset.height);
    const QString path = isValidMediaFile(asset.file, asset.contentHash) ? containedPath(snapshot.folder, asset.file)
                                                                         : QString();
    if (path.isEmpty()) {
        out.status = MediaStatus::InvalidPath;
        out.message = QStringLiteral("\"%1\" can't be shown: the library's record of its file is damaged.")
                          .arg(asset.originalName);
        return out;
    }
    const QFileInfo file(path);
    if (!file.isFile() || file.size() == 0) {
        out.status = MediaStatus::Missing;
        out.message = QStringLiteral("\"%1\" is missing from the media folder. Import it again.").arg(asset.originalName);
        return out;
    }
    out.status = MediaStatus::Ok;
    out.path = path;
    return out;
}

MediaCheck withDownloadState(MediaCheck check, const MediaSnapshot &snapshot, const QUuid &id)
{
    const MediaStatus state = snapshot.downloadState(id);
    if (isInCloud(state) && (check.ok() || isInCloud(check.status))) {
        check.status = state;
        check.message = inCloudMessage(state, {check.name});
    }
    return check;
}

MediaCheck verifyMedia(const MediaSnapshot &snapshot, const QUuid &id, const MediaDecode &decode,
                       const std::atomic_bool *stop, const std::optional<KnownGood> &knownGood,
                       const NeedsDownload &needsDownload)
{
    MediaCheck out = checkMedia(snapshot, id);
    if (!out.ok())
        return out;
    const auto inCloud = [&] {
        out.status = MediaStatus::NotDownloaded;
        out.message = inCloudMessage(out.status, {out.name});
        return out;
    };
    if (needsDownload(out.path))
        return inCloud();
    const MediaAsset &asset = snapshot.assets[id];
    const QFileInfo file(out.path);
    const KnownGood now{file.size(), file.lastModified(QTimeZone::UTC)};
    if (now != knownGood) {
        const FileHash hash = hashFile(out.path, stop);
        if (hash.cancelled) {
            out.status = MediaStatus::Stopped;
            out.message = QStringLiteral("Checking \"%1\" was stopped.").arg(asset.originalName);
            return out;
        }
        if (!hash.ok() && needsDownload(out.path))
            return inCloud();   // macOS removed it from this Mac during the read
        if (!hash.ok()) {   // there a moment ago, but unreadable: the same fix as missing
            out.status = MediaStatus::Missing;
            out.message = QStringLiteral("\"%1\" can't be read: %2").arg(asset.originalName, hash.error);
            return out;
        }
        if (hash.hash != asset.contentHash) {
            out.status = MediaStatus::HashMismatch;
            out.message = QStringLiteral("\"%1\" has changed or is damaged on disk. Import it again.").arg(asset.originalName);
            return out;
        }
    }
    if (const QString why = decode(out.path, asset.kind); !why.isEmpty()) {
        if (needsDownload(out.path))
            return inCloud();   // macOS removed it before the decode
        out.status = MediaStatus::Undecodable;
        out.message = QStringLiteral("\"%1\" can't be shown: %2").arg(asset.originalName, why);
        return out;
    }
    out.verified = now;
    return out;
}

} // namespace visualis

#include "media/mediaplaylist.h"

#include <algorithm>

namespace visualis {

namespace {

QJsonObject mediaPlaylistToJson(const MediaPlaylist &playlist)
{
    QJsonArray media;
    for (const QUuid &asset : playlist.media)
        media.append(asset.toString(QUuid::WithoutBraces));
    for (const QJsonValue &entry : playlist.unread)
        media.append(entry);
    QJsonObject o = playlist.extra;
    o["id"] = playlist.id.toString(QUuid::WithoutBraces);
    o["name"] = playlist.name;
    o["media"] = media;
    return o;
}

std::optional<MediaPlaylist> mediaPlaylistFromJson(const QJsonValue &json, QString *problem)
{
    QJsonObject o = json.toObject();
    MediaPlaylist playlist;
    playlist.id = QUuid::fromString(o.take("id").toString());
    playlist.name = o.take("name").toString().trimmed();
    const QJsonValue media = o.take("media");
    if (playlist.id.isNull())
        *problem = QStringLiteral("it has no id");
    else if (playlist.name.isEmpty())
        *problem = QStringLiteral("it has no name");
    else if (!media.isArray() && !media.isUndefined())
        *problem = QStringLiteral("its files can't be read");
    if (!problem->isEmpty())
        return std::nullopt;
    const QJsonArray stored = media.toArray();
    QList<QUuid> files;
    for (const QJsonValue &entry : stored) {
        if (const QUuid asset = QUuid::fromString(entry.toString()); !asset.isNull())
            files << asset;
        else
            playlist.unread.append(entry);
    }
    playlist.add(files);
    // The playlist is still usable without them.
    if (const qsizetype left = stored.size() - playlist.media.size(); left > 0)
        *problem = QStringLiteral("%1 of its %2 files can't be read or are listed twice, so they don't show")
                       .arg(left).arg(stored.size());
    playlist.extra = o;
    return playlist;
}

} // namespace

qsizetype MediaPlaylist::add(const QList<QUuid> &assets)
{
    const qsizetype before = media.size();
    // A set, because an imported file can list a hundred thousand ids.
    QSet<QUuid> has(media.cbegin(), media.cend());
    for (const QUuid &asset : assets) {
        if (asset.isNull() || has.contains(asset))
            continue;
        has.insert(asset);
        media << asset;
    }
    return media.size() - before;
}

bool MediaPlaylist::move(const QUuid &asset, qsizetype to)
{
    const qsizetype from = media.indexOf(asset);
    if (from < 0)
        return false;
    media.move(from, std::clamp<qsizetype>(to, 0, media.size() - 1));
    return true;
}

qsizetype MediaPlaylist::keepOnly(const std::optional<QSet<QUuid>> &known)
{
    return known ? media.removeIf([&known](const QUuid &asset) { return !known->contains(asset); }) : 0;
}

const SavedListKind<MediaPlaylist> &savedMediaPlaylists()
{
    static const SavedListKind<MediaPlaylist> kind{{QStringLiteral("media playlist"), QStringLiteral("media playlists"),
                                                    mediaPlaylistToJson, mediaPlaylistFromJson},
                                                   QStringLiteral("media_playlists")};
    return kind;
}

} // namespace visualis

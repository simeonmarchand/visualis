#include "media/mediaplaylist.h"

#include <algorithm>

namespace visualis {

namespace {

QJsonObject mediaPlaylistToJson(const MediaPlaylist &playlist)
{
    QJsonArray media;
    for (const QUuid &asset : playlist.media)
        media.append(asset.toString(QUuid::WithoutBraces));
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
    if (playlist.id.isNull())
        *problem = QStringLiteral("it has no id");
    else if (playlist.name.isEmpty())
        *problem = QStringLiteral("it has no name");
    if (!problem->isEmpty())
        return std::nullopt;
    const QJsonValue media = o.take("media");
    if (!media.isArray() && !media.isUndefined())
        *problem = QStringLiteral("its files can't be read, so it's empty");
    const QJsonArray stored = media.toArray();
    for (const QJsonValue &entry : stored)
        playlist.add(QUuid::fromString(entry.toString()));
    // The playlist is still usable without them.
    if (const qsizetype dropped = stored.size() - playlist.media.size(); dropped > 0)
        *problem = QStringLiteral("%1 of its %2 files can't be read or are listed twice, so they were left out")
                       .arg(dropped).arg(stored.size());
    playlist.extra = o;
    return playlist;
}

} // namespace

bool MediaPlaylist::add(const QUuid &asset)
{
    if (asset.isNull() || media.contains(asset))
        return false;
    media << asset;
    return true;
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

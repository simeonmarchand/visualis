#pragma once

#include "live/savedlist.h"

#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

// A named list of the library's images and videos, in an order the operator sets (#419). It holds
// references, so a file can be in several playlists. Each file is in a playlist at most once. Change
// `media` through the functions here, which keep that rule.
struct MediaPlaylist {
    QUuid id;
    QString name;
    // Asset ids. An id can outlive its asset. Such an id isn't shown, and an edit to the playlist's files
    // drops it.
    QList<QUuid> media;
    QJsonObject extra;   // stored fields this version doesn't use, so saving the list keeps them

    // Adds the file at the end. Returns false for a null id or a file that's already in the playlist.
    bool add(const QUuid &asset);
    // Moves the file to place `to`, or to the nearest end. Returns false when it isn't in the playlist.
    bool move(const QUuid &asset, qsizetype to);
    // Drops the files that aren't in `known`, which is the library's asset ids (MediaStore::ids()). Drops
    // none when they couldn't be read. Returns how many it dropped.
    qsizetype keepOnly(const std::optional<QSet<QUuid>> &known);

    bool operator==(const MediaPlaylist &) const = default;
};

// The saved list of media playlists, for savedlist.h and savedliststore.h. Each is stored as
// {"id", "name", "media": ["<asset id>", …]} and its `extra`.
const SavedListKind<MediaPlaylist> &savedMediaPlaylists();

} // namespace visualis

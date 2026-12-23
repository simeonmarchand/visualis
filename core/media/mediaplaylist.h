#pragma once

#include "live/savedlist.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

// A named list of the library's images and videos, in an order the operator sets (#419). It holds
// references, so a file can be in several playlists. A playlist has each file at most once. Add
// and move files through the functions here, because they enforce that rule.
struct MediaPlaylist {
    QUuid id;
    QString name;
    // Asset ids. An id can remain after its asset is deleted. The app doesn't show such an id, and the next
    // edit to the playlist's files removes it.
    QList<QUuid> media;
    QJsonObject extra;   // stored fields this version doesn't use, so saving the list keeps them
    // Entries of the stored `media` that this version can't read, such as a newer version's. Saving the
    // list writes them back after the files.
    QJsonArray unread = {};

    // Adds the files at the end, in this order. Leaves out null ids and files that are already in the
    // playlist. Returns how many it added.
    qsizetype add(const QList<QUuid> &assets);
    // Moves the file to position `to`, or to the nearest end. Returns false when it isn't in the playlist.
    bool move(const QUuid &asset, qsizetype to);
    // Removes the files that aren't in `known`, which is the library's asset ids (MediaStore::ids()).
    // Removes none when the ids couldn't be read. Returns how many it removed.
    qsizetype keepOnly(const std::optional<QSet<QUuid>> &known);

    bool operator==(const MediaPlaylist &) const = default;
};

// The saved list of media playlists, for savedlist.h and savedliststore.h. Each playlist is stored as
// {"id", "name", "media": ["<asset id>", …]} and its `extra`. If `media` isn't an array, this version
// skips the playlist, and saving the list keeps it as stored.
const SavedListKind<MediaPlaylist> &savedMediaPlaylists();

} // namespace visualis

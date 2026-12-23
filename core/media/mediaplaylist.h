#pragma once

#include "live/savedlist.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QUuid>

namespace visualis {

// A named list of the library's images and videos, in an order the operator sets (#419). It holds
// references, so a file can be in several playlists. Each file is in a playlist at most once.
struct MediaPlaylist {
    QUuid id;
    QString name;
    // Asset ids. An id can outlive its asset. Such an id isn't shown, and is dropped the next time the
    // playlist is saved.
    QList<QUuid> media;
    QJsonObject extra;   // stored fields this version doesn't use, so saving the list keeps them

    bool operator==(const MediaPlaylist &) const = default;
};

// The saved list of media playlists, for savedlist.h and savedliststore.h. Each is stored as
// {"id", "name", "media": ["<asset id>", …]} and its `extra`.
const SavedListKind<MediaPlaylist> &savedMediaPlaylists();

} // namespace visualis

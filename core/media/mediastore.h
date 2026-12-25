#pragma once

#include "media/mediaasset.h"

#include <QList>
#include <QSet>
#include <QStringList>
#include <optional>

namespace visualis {

class Library;

// The library setting that holds the church logo's asset id without braces (#360).
inline const QString kChurchLogoSetting = QStringLiteral("church_logo");

// Reads and writes media assets in a Library, as SongStore does songs. Only the database
// and deleting an asset's files: imports publish files with publishPartial (mediafiles.h).
//
// Writes don't wait for the library's write lock: when another program holds it they fail at
// once with `busy` set, and the caller retries later (as PlanImporter does, #88), so the GUI
// thread never stalls on it.
class MediaStore
{
public:
    explicit MediaStore(Library &library);

    struct Result {
        bool ok = true;
        QString error;      // for the operator
        bool busy = false;  // another program holds the library's write lock; try again
    };

    // Inserts a new asset (giving it an id and a created time) or updates an existing one.
    // Refuses a second asset with the same content hash, and a file that isn't the hash's.
    Result save(MediaAsset &asset);
    // Adds `asset` with its own id and created time, as importing another library's export does
    // (#540). Refuses an id or content hash the library already has.
    Result insert(const MediaAsset &asset);
    // Sets the video's end action (#495) and changes nothing else on the row. Refuses a still
    // image.
    Result setAtEnd(const QUuid &id, MediaAsset::AtEnd atEnd);
    // Changes only the scaling of an image or video (#420). Fails when the asset was deleted.
    Result setScaling(const QUuid &id, MediaAsset::Scaling scaling);
    // Sets how long the stills stay up (#574). It saves all of them or none. 0 means they stay until
    // something replaces them. Refuses a video, and a length outside the limits in medialimits.h.
    Result setStillMs(const QList<QUuid> &ids, qint64 ms);
    // Loading checks each row: one whose file isn't exactly its hash's path ("../..", an
    // absolute path) comes back with an empty `file`, so nothing is ever opened or deleted
    // outside the media folder.
    std::optional<MediaAsset> load(const QUuid &id) const;
    std::optional<MediaAsset> findByHash(const QString &hash) const;
    // Every asset, sorted by original name, ignoring case.
    QList<MediaAsset> list() const;
    // What shows the asset, so deleting it can ask first: the titles of the services with it as
    // a media item, an item's background, or their default, newest first; and of the songs
    // with it as their own default, a group's default, a slide's own background (#607), or their
    // artwork. Each song appears once, sorted by title. It also returns the names of the templates
    // with it as their background (#535), sorted by name. The props that show it (#376) and the
    // macros that set it as the background (#428) follow, in their lists' order.
    struct UsedBy {
        QStringList services;
        QStringList songs;
        QStringList templates;
        bool churchLogo = false;
        QStringList props;
        QStringList macros;
        bool isEmpty() const
        {
            return services.isEmpty() && songs.isEmpty() && templates.isEmpty() && !churchLogo && props.isEmpty()
                && macros.isEmpty();
        }
        bool operator==(const UsedBy &) const = default;
    };
    // Returns nothing when a read failed, or when the saved props or macros aren't a readable list. A
    // caller must not treat that as an unused asset.
    std::optional<UsedBy> usedBy(const QUuid &id) const;
    // Deletes the asset's row, then its file and thumbnail if no other row uses them.
    Result remove(const QUuid &id);
    // Whether any asset row or presentation slide row stores this file. The path is relative to
    // media/. Also true when the read fails, so a caller keeps the file. The next sweep removes it if
    // nothing uses it.
    bool isReferenced(const QString &file) const;
    // Returns every asset's and presentation slide's content hash, or nothing if the database
    // couldn't be read. A sweep given a partial set would delete files that are in use (#114, #345).
    std::optional<QSet<QString>> contentHashes() const;
    // Returns every asset's id, or nothing if the database couldn't be read. A caller that removes the ids
    // of deleted assets (#419) must not treat a failed read as an empty library.
    std::optional<QSet<QUuid>> ids() const;

    // The thumbnail's absolute path inside the media folder, or empty when the hash isn't
    // valid or the path would resolve outside it (containedPath). Checked again on every
    // call: the folders can change under a running app. An asset's own file is found with
    // checkMedia (mediaresolve.h).
    QString thumbnailPath(const MediaAsset &asset) const;

private:
    Library &m_library;
};

} // namespace visualis

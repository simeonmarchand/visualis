#pragma once

#include "live/savedlistmodel.h"
#include "media/mediaplaylist.h"

#include <QList>
#include <QPointer>
#include <QSet>
#include <QUrl>

#include <optional>

class MediaLibrary;
class QJSEngine;
class QQmlEngine;

// The library's media playlists (#419), which the media pane shows and edits. A playlist lists files
// and doesn't own them, so no edit here deletes a file. MediaLibrary::assetsIn() gives the files to show.
class MediaPlaylists
#ifdef Q_MOC_RUN
    : public SavedListModel   // see SavedListModelOf
#else
    : public SavedListModelOf<visualis::MediaPlaylist>
#endif
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The playlists as {id, name}, for menus.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY listChanged)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole };

    MediaPlaylists(SongLibrary *songs, MediaLibrary *media, QObject *parent = nullptr);
    static MediaPlaylists *create(QQmlEngine *qml, QJSEngine *);

    QVariantList entries() const;

    // The roles are playlistId and name.
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The playlists that don't have this file, as {id, name}.
    Q_INVOKABLE QVariantList entriesWithout(const QString &asset) const;
    // The names of the playlists that have this file.
    Q_INVOKABLE QStringList namesWith(const QString &asset) const;
    // The asset ids of the playlist's files, in order, or none when there's no such playlist. Leaves out
    // files that were deleted from the library, so this also changes with MediaLibrary's `revision`.
    Q_INVOKABLE QStringList mediaIn(const QString &id) const;

    // Adds a playlist with these files at the end of the list. Returns its id, or "" when it couldn't
    // be saved. Refuses a name that another playlist has, ignoring case.
    Q_INVOKABLE QString add(const QString &name, const QStringList &assets = {});
    Q_INVOKABLE bool rename(const QString &id, const QString &name);
    // Adds the files that aren't in the playlist yet to its end, in this order.
    Q_INVOKABLE bool addMedia(const QString &id, const QStringList &assets);
    Q_INVOKABLE bool removeMedia(const QString &id, const QString &asset);
    // Moves the file to position `to` among the playlist's files, or to the nearest end.
    Q_INVOKABLE bool moveMedia(const QString &id, const QString &asset, int to);
    // Imports as MediaLibrary::importFiles() does, and then adds the files to the end of the playlist, also
    // those the library already had. If they can't be added, the import's report says so.
    Q_INVOKABLE bool importFiles(const QString &id, const QList<QUrl> &urls);

private:
    // The library's asset ids, for MediaPlaylist::keepOnly().
    std::optional<QSet<QUuid>> knownFiles() const;
    // As addMedia(). Returns how many files it added, or nothing when the edit failed.
    std::optional<qsizetype> addFiles(const QString &id, const QList<QUuid> &files);
    // The name to save, or nothing, with the edit refused, when it can't be used.
    std::optional<QString> usableName(const QString &name, qsizetype exceptRow = -1);

    QPointer<MediaLibrary> m_media;
};

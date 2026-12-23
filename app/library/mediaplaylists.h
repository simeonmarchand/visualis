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

// The library's media playlists (#419). The media pane shows and edits them. A playlist only lists
// files, so no edit here deletes a file. MediaLibrary::assetsIn() returns the files to show.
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
    // Returns the playlists as {id, name}, for menus.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY listChanged)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole };

    MediaPlaylists(SongLibrary *songs, MediaLibrary *media, QObject *parent = nullptr);
    static MediaPlaylists *create(QQmlEngine *qml, QJSEngine *);

    QVariantList entries() const;

    // The roles are playlistId and name.
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Returns the playlists that don't have this file, as {id, name}.
    Q_INVOKABLE QVariantList entriesWithout(const QString &asset) const;
    // Returns the names of the playlists that have this file.
    Q_INVOKABLE QStringList namesWith(const QString &asset) const;
    // Returns the asset ids of the playlist's files, in order, or none when the playlist doesn't exist.
    // Leaves out files deleted from the library, so the result also changes with MediaLibrary's `revision`.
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
    // Imports files the way MediaLibrary::importFiles() does, then adds them to the end of the playlist.
    // That includes files the library already had. If they can't be added, the import's report says so.
    Q_INVOKABLE bool importFiles(const QString &id, const QList<QUrl> &urls);

private:
    // Returns the library's asset ids, for MediaPlaylist::keepOnly().
    std::optional<QSet<QUuid>> knownFiles() const;
    // Does the same as addMedia(). Returns how many files it added, or nothing when the edit failed.
    std::optional<qsizetype> addFiles(const QString &id, const QList<QUuid> &files);
    // Returns the name to save. When the name can't be used, refuses the edit and returns nothing.
    std::optional<QString> usableName(const QString &name, qsizetype exceptRow = -1);

    QPointer<MediaLibrary> m_media;
};

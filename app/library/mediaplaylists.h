#pragma once

#include "live/savedlistmodel.h"
#include "media/mediaplaylist.h"

#include <QList>
#include <QPointer>
#include <QUrl>

#include <functional>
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
    // Increases on every change to the list, so bindings that call mediaIn() update.
    Q_PROPERTY(int revision READ revision NOTIFY listChanged)
    // The playlists as {id, name}, for menus.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY listChanged)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole };

    MediaPlaylists(SongLibrary *songs, MediaLibrary *media, QObject *parent = nullptr);
    static MediaPlaylists *create(QQmlEngine *qml, QJSEngine *);

    int revision() const { return m_revision; }
    QVariantList entries() const;

    // The roles are playlistId and name.
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The playlists that don't have this file, as {id, name}.
    Q_INVOKABLE QVariantList entriesWithout(const QString &asset) const;
    // The asset ids in the playlist, in order, or none when there's no such playlist.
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
    // Takes a file that was deleted from the library out of every playlist.
    void forget(const QUuid &asset);
    // `ids` without repeats and without the files the library no longer has.
    QList<QUuid> existing(const QList<QUuid> &ids) const;
    // The name to save, or nothing, with the edit refused, when it can't be used.
    std::optional<QString> usableName(const QString &name, qsizetype exceptRow = -1);
    // Saves an edit to one playlist. `edit` gets it without the files the library no longer has.
    bool change(qsizetype row, const std::function<void(visualis::MediaPlaylist &)> &edit);

    QPointer<MediaLibrary> m_media;
    int m_revision = 0;
};

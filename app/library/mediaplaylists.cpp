#include "library/mediaplaylists.h"

#include "library/medialibrary.h"
#include "media/mediastore.h"

#include <QQmlEngine>
#include <QSet>

#include <algorithm>

using namespace visualis;

namespace {

QString text(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

QList<QUuid> uuids(const QStringList &ids)
{
    QList<QUuid> out;
    for (const QString &id : ids)
        out << QUuid::fromString(id);
    return out;
}

QVariantMap entry(const MediaPlaylist &playlist)
{
    return {{QStringLiteral("id"), text(playlist.id)}, {QStringLiteral("name"), playlist.name}};
}

} // namespace

MediaPlaylists::MediaPlaylists(SongLibrary *songs, MediaLibrary *media, QObject *parent)
    : SavedListModelOf(songs, savedMediaPlaylists(), parent)
    , m_media(media)
{
    // This is connected before any binding, so a binding reads the new revision.
    connect(this, &SavedListModel::listChanged, this, [this] { ++m_revision; });
    if (media)
        connect(media, &MediaLibrary::assetRemoved, this, &MediaPlaylists::forget);
}

MediaPlaylists *MediaPlaylists::create(QQmlEngine *qml, QJSEngine *)
{
    return new MediaPlaylists(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                              qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"));
}

QVariant MediaPlaylists::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= items().size())
        return {};
    const MediaPlaylist &playlist = items()[index.row()];
    switch (role) {
    case IdRole: return text(playlist.id);
    case NameRole: return playlist.name;
    default: return {};
    }
}

QHash<int, QByteArray> MediaPlaylists::roleNames() const
{
    return {{IdRole, "playlistId"}, {NameRole, "name"}};
}

QVariantList MediaPlaylists::entries() const
{
    QVariantList entries;
    for (const MediaPlaylist &playlist : items())
        entries << entry(playlist);
    return entries;
}

QVariantList MediaPlaylists::entriesWithout(const QString &asset) const
{
    const QUuid file = QUuid::fromString(asset);
    QVariantList entries;
    for (const MediaPlaylist &playlist : items()) {
        if (!playlist.media.contains(file))
            entries << entry(playlist);
    }
    return entries;
}

QStringList MediaPlaylists::mediaIn(const QString &id) const
{
    QStringList media;
    if (const qsizetype row = rowOf(id); row >= 0) {
        for (const QUuid &asset : items()[row].media)
            media << text(asset);
    }
    return media;
}

QList<QUuid> MediaPlaylists::existing(const QList<QUuid> &ids) const
{
    // Asks the library itself, because an import can have added files that MediaLibrary hasn't read yet.
    // If the read fails, no id is dropped.
    const std::optional<QSet<QUuid>> known = MediaStore(*library()).ids();
    QList<QUuid> out;
    for (const QUuid &id : ids) {
        if ((!known || known->contains(id)) && !out.contains(id))
            out << id;
    }
    return out;
}

std::optional<QString> MediaPlaylists::usableName(const QString &name, qsizetype exceptRow)
{
    const QString usable = name.trimmed();
    if (usable.isEmpty()) {
        refuse(tr("A playlist needs a name."));
        return std::nullopt;
    }
    for (qsizetype i = 0; i < items().size(); ++i) {
        if (i != exceptRow && items()[i].name.compare(usable, Qt::CaseInsensitive) == 0) {
            refuse(tr("There's already a playlist named \"%1\".").arg(items()[i].name));
            return std::nullopt;
        }
    }
    return usable;
}

bool MediaPlaylists::change(qsizetype row, const std::function<void(MediaPlaylist &)> &edit)
{
    QList<MediaPlaylist> next = items();
    next[row].media = existing(next[row].media);
    edit(next[row]);
    return commit(next);
}

QString MediaPlaylists::add(const QString &name, const QStringList &assets)
{
    if (!refresh())
        return {};
    const std::optional<QString> usable = usableName(name);
    if (!usable)
        return {};
    const MediaPlaylist playlist{QUuid::createUuid(), *usable, existing(uuids(assets)), {}};
    return commit(items() + QList<MediaPlaylist>{playlist}) ? text(playlist.id) : QString();
}

bool MediaPlaylists::rename(const QString &id, const QString &name)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    const std::optional<QString> usable = usableName(name, row);
    return usable && change(row, [&](MediaPlaylist &playlist) { playlist.name = *usable; });
}

bool MediaPlaylists::addMedia(const QString &id, const QStringList &assets)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    const QList<QUuid> files = existing(uuids(assets));
    if (files.isEmpty())
        return refuse(tr("The file is no longer in the library, so it wasn't added to the playlist."));
    return change(row, [&](MediaPlaylist &playlist) {
        for (const QUuid &file : files) {
            if (!playlist.media.contains(file))
                playlist.media << file;
        }
    });
}

bool MediaPlaylists::removeMedia(const QString &id, const QString &asset)
{
    const qsizetype row = find(id);
    return row >= 0
           && change(row, [&](MediaPlaylist &playlist) { playlist.media.removeAll(QUuid::fromString(asset)); });
}

bool MediaPlaylists::moveMedia(const QString &id, const QString &asset, int to)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    const QUuid file = QUuid::fromString(asset);
    if (!items()[row].media.contains(file))
        return refuse(tr("The file is no longer in the playlist."));
    return change(row, [&](MediaPlaylist &playlist) {
        if (const qsizetype from = playlist.media.indexOf(file); from >= 0)
            playlist.media.move(from, std::clamp<qsizetype>(to, 0, playlist.media.size() - 1));
    });
}

void MediaPlaylists::forget(const QUuid &asset)
{
    // A failure does no harm, so it isn't reported: the id doesn't show, and the playlist's next edit
    // drops it.
    if (!refresh())
        return clearReport();
    QList<MediaPlaylist> next = items();
    for (MediaPlaylist &playlist : next)
        playlist.media.removeAll(asset);
    if (next != items() && !commit(next))
        clearReport();
}

bool MediaPlaylists::importFiles(const QString &id, const QList<QUrl> &urls)
{
    const QString name = fields(id).value(QStringLiteral("name")).toString();
    return m_media && m_media->importFiles(urls, [self = QPointer(this), id, name](const QList<QUuid> &files) {
        QStringList assets;
        for (const QUuid &file : files)
            assets << text(file);
        if (!self || self->addMedia(id, assets))
            return QString();
        const QString why = self->report();
        self->clearReport();   // the import's report says it
        return tr("The files are in All Media, but not in the playlist \"%1\": %2").arg(name, why);
    });
}

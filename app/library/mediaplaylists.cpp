#include "library/mediaplaylists.h"

#include "library/medialibrary.h"
#include "media/mediastore.h"

#include <QQmlEngine>
#include <QSet>

#include <utility>

using namespace visualis;

namespace {

QString text(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

QVariantMap entry(const MediaPlaylist &playlist)
{
    return {{QStringLiteral("id"), text(playlist.id)}, {QStringLiteral("name"), playlist.name}};
}

} // namespace

MediaPlaylists::MediaPlaylists(SongLibrary *songs, MediaLibrary *media, QObject *parent)
    : SavedListModelOf(songs, savedMediaPlaylists(), parent)
    , m_media(media)
{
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

QStringList MediaPlaylists::namesWith(const QString &asset) const
{
    const QUuid file = QUuid::fromString(asset);
    QStringList names;
    for (const MediaPlaylist &playlist : items()) {
        if (playlist.media.contains(file))
            names << playlist.name;
    }
    return names;
}

QStringList MediaPlaylists::mediaIn(const QString &id) const
{
    const qsizetype row = rowOf(id);
    if (row < 0 || !m_media)
        return {};
    const MediaSnapshot library = m_media->snapshot();
    QStringList media;
    for (const QUuid &asset : items()[row].media) {
        if (library.assets.contains(asset))
            media << text(asset);
    }
    return media;
}

std::optional<QSet<QUuid>> MediaPlaylists::knownFiles() const
{
    // Asks the library itself, because an import can have added files that MediaLibrary hasn't read yet.
    return MediaStore(*library()).ids();
}

std::optional<QString> MediaPlaylists::usableName(const QString &name, qsizetype exceptRow)
{
    const QString usable = name.trimmed();
    if (usable.isEmpty())
        refuse(tr("A playlist needs a name."));
    else if (hasName(usable, exceptRow))
        refuse(tr("There's already a playlist named \"%1\".").arg(usable));
    else
        return usable;
    return std::nullopt;
}

QString MediaPlaylists::add(const QString &name, const QStringList &assets)
{
    if (!refresh())
        return {};
    const std::optional<QString> usable = usableName(name);
    if (!usable)
        return {};
    MediaPlaylist playlist{QUuid::createUuid(), *usable, {}, {}};
    for (const QString &asset : assets)
        playlist.add(QUuid::fromString(asset));
    playlist.keepOnly(knownFiles());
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
    QList<QUuid> files;
    for (const QString &asset : assets)
        files << QUuid::fromString(asset);
    return addFiles(id, files).has_value();
}

std::optional<qsizetype> MediaPlaylists::addFiles(const QString &id, const QList<QUuid> &files)
{
    const qsizetype row = find(id);
    if (row < 0)
        return std::nullopt;
    const std::optional<QSet<QUuid>> known = knownFiles();
    MediaPlaylist wanted;
    for (const QUuid &file : files)
        wanted.add(file);
    wanted.keepOnly(known);
    if (wanted.media.isEmpty()) {
        refuse(tr("The file is no longer in the library, so it wasn't added to the playlist."));
        return std::nullopt;
    }
    qsizetype added = 0;
    const bool saved = change(row, [&](MediaPlaylist &playlist) {
        playlist.keepOnly(known);
        for (const QUuid &file : std::as_const(wanted.media))
            added += playlist.add(file) ? 1 : 0;
    });
    return saved ? std::optional(added) : std::nullopt;
}

bool MediaPlaylists::removeMedia(const QString &id, const QString &asset)
{
    const qsizetype row = find(id);
    return row >= 0 && change(row, [&](MediaPlaylist &playlist) {
        playlist.keepOnly(knownFiles());
        playlist.media.removeOne(QUuid::fromString(asset));
    });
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
        playlist.keepOnly(knownFiles());   // first, because `to` counts only the files shown
        playlist.move(file, to);
    });
}

bool MediaPlaylists::importFiles(const QString &id, const QList<QUrl> &urls)
{
    const QString name = fields(id).value(QStringLiteral("name")).toString();
    return m_media && m_media->importFiles(urls, [self = QPointer(this), id, name](const QList<QUuid> &files) {
        if (!self)
            return QString();
        if (const std::optional<qsizetype> added = self->addFiles(id, files)) {
            return *added == 0 ? tr("Already in the playlist \"%1\".").arg(name)
                 : *added == 1 ? tr("Added 1 file to the playlist \"%1\".").arg(name)
                               : tr("Added %1 files to the playlist \"%2\".").arg(*added).arg(name);
        }
        const QString why = self->report();
        self->clearReport();   // the import's report says it
        return tr("The files are in All Media, but not in the playlist \"%1\": %2").arg(name, why);
    });
}

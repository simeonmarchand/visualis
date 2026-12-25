#include "live/props.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

// `prop` with these fields changed.
Prop changed(Prop prop, const QVariantMap &fields)
{
    const auto take = [&fields](const char *key, auto set) {
        if (const auto value = fields.constFind(QLatin1String(key)); value != fields.cend())
            set(*value);
    };
    take("name", [&](const QVariant &v) { prop.name = v.toString().trimmed(); });
    take("picture", [&](const QVariant &v) { prop.kind = v.toBool() ? PropKind::Picture : PropKind::Text; });
    take("text", [&](const QVariant &v) { prop.text = v.toString().trimmed(); });
    take("color", [&](const QVariant &v) { prop.color = v.toString().toUpper(); });
    take("bold", [&](const QVariant &v) { prop.bold = v.toBool(); });
    take("fill", [&](const QVariant &v) { prop.fill = v.toBool(); });
    take("media", [&](const QVariant &v) { prop.media = QUuid::fromString(v.toString()); });
    take("place", [&](const QVariant &v) { prop.place = PropPlace(std::clamp(v.toInt(), 0, kPropPlaces - 1)); });
    const PropSizes sizes = propSizes(prop.kind);
    take("size", [&](const QVariant &v) { prop.size = v.toDouble(); });
    prop.size = std::clamp(prop.size, sizes.smallest, sizes.largest);
    return prop;
}

} // namespace

Props::Props(SongLibrary *songs, MediaLibrary *media, QObject *parent)
    : SavedListModelOf(songs, savedProps(), parent)
    , m_media(media)
{
    if (media) {
        connect(media, &MediaLibrary::snapshotChanged, this, [this] {
            if (rowCount() > 0)
                emit dataChanged(index(0), index(rowCount() - 1), {FileRole, ProblemRole});
        });
    }
}

Props *Props::create(QQmlEngine *qml, QJSEngine *)
{
    return new Props(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                     qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"));
}

MediaCheck Props::checkPicture(const Prop &prop) const
{
    MediaCheck check = checkMedia(m_media ? m_media->snapshot() : MediaSnapshot{}, prop.media);
    if (check.ok() && check.kind != MediaAsset::Kind::Image) {
        check.status = MediaStatus::Undecodable;
        check.message = tr("It's a video, not a picture.");
    }
    return check;
}

QVariant Props::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= items().size())
        return {};
    const Prop &p = items()[index.row()];
    const bool picture = p.kind == PropKind::Picture;
    switch (role) {
    case IdRole: return p.id.toString(QUuid::WithoutBraces);
    case NameRole: return p.name;
    case PictureRole: return picture;
    case TextRole: return p.text;
    case ColorRole: return p.color;
    case BoldRole: return p.bold;
    case FillRole: return p.fill;
    case MediaRole: return p.media.isNull() ? QString() : p.media.toString(QUuid::WithoutBraces);
    case PlaceRole: return int(p.place);
    case SizeRole: return p.size;
    case FileRole: {
        const MediaCheck check = picture ? checkPicture(p) : MediaCheck{};
        return check.ok() ? QUrl::fromLocalFile(check.path) : QUrl();
    }
    case ProblemRole: return picture ? checkPicture(p).message : QString();
    default: return {};
    }
}

QHash<int, QByteArray> Props::roleNames() const
{
    return {{IdRole, "propId"}, {NameRole, "name"}, {PictureRole, "picture"}, {TextRole, "text"},
            {ColorRole, "color"}, {BoldRole, "bold"}, {FillRole, "fill"}, {MediaRole, "media"},
            {PlaceRole, "place"}, {SizeRole, "size"}, {FileRole, "file"}, {ProblemRole, "pictureProblem"}};
}

bool Props::usable(const Prop &prop)
{
    const QString why = propProblem(prop);
    return why.isEmpty() || refuse(tr("The prop can't be saved: %1.").arg(why));
}

bool Props::add(const QVariantMap &fields)
{
    Prop prop = changed({.id = QUuid::createUuid()}, fields);
    if (!fields.contains("size"))
        prop.size = propSizes(prop.kind).usual;
    return refresh() && usable(prop) && commit(items() + PropList{prop});
}

bool Props::edit(const QString &id, const QVariantMap &fields)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    PropList next = items();
    next[row].edit(changed(next[row], fields));
    if (!usable(next[row]) || !commit(next))
        return false;
    emit propEdited(next[row]);
    return true;
}

bool Props::remove(const QString &id)
{
    if (!SavedListModelOf::remove(id))
        return false;
    emit propRemoved(QUuid::fromString(id));
    return true;
}

LiveProp Props::draft(const QVariantMap &fields) const
{
    LiveProp live{changed({}, fields), {}};
    if (live.isPicture()) {
        if (const MediaCheck check = checkPicture(live.prop); check.ok())
            live.picture = check.path;
    }
    return live;
}

QVariantMap Props::sizes(bool picture)
{
    const PropSizes sizes = propSizes(picture ? PropKind::Picture : PropKind::Text);
    return {{"smallest", sizes.smallest}, {"largest", sizes.largest}, {"usual", sizes.usual}};
}

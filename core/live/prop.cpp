#include "live/prop.h"

#include "library/hexcolor.h"

#include <algorithm>
#include <array>

namespace visualis {

namespace {

constexpr double kMargin = 0.03;

constexpr std::array<const char *, kPropPlaces> kPlaceNames{"top-left", "top", "top-right", "left", "center",
                                                            "right", "bottom-left", "bottom", "bottom-right"};

QString placeName(PropPlace place)
{
    return QString::fromLatin1(kPlaceNames.at(size_t(place)));
}

std::optional<PropPlace> placeFromName(const QString &name)
{
    const auto found = std::ranges::find_if(kPlaceNames, [&name](const char *n) { return name == QLatin1String(n); });
    if (found == kPlaceNames.end())
        return std::nullopt;
    return PropPlace(found - kPlaceNames.begin());
}

bool usableSize(PropKind kind, double size)
{
    const PropSizes sizes = propSizes(kind);
    return size >= sizes.smallest && size <= sizes.largest;
}

} // namespace

PropSizes propSizes(PropKind kind)
{
    return kind == PropKind::Text ? PropSizes{0.02, 0.3, kDefaultPropTextSize}
                                  : PropSizes{0.02, 1, kDefaultPropPictureSize};
}

QString propProblem(const Prop &prop)
{
    if (prop.name.trimmed().isEmpty() || prop.name.size() > kMaxPropNameLength)
        return QStringLiteral("it needs a name, up to %1 characters").arg(kMaxPropNameLength);
    if (prop.kind == PropKind::Picture)
        return prop.media.isNull() ? QStringLiteral("it has no picture") : QString();
    if (prop.text.trimmed().isEmpty() || prop.text.size() > kMaxPropTextLength)
        return QStringLiteral("it needs text, up to %1 characters").arg(kMaxPropTextLength);
    return {};
}

void Prop::edit(const Prop &to)
{
    QJsonObject kept = extra;
    if (to.color != color)
        kept.remove("color");
    if (to.place != place)
        kept.remove("place");
    if (to.size != size || to.kind != kind)
        kept.remove("size");
    const QUuid own = id;
    *this = to;
    id = own;
    extra = kept;
}

QJsonObject propToJson(const Prop &prop)
{
    QJsonObject o = prop.extra;
    o["id"] = prop.id.toString(QUuid::WithoutBraces);
    o["name"] = prop.name;
    o["kind"] = prop.kind == PropKind::Text ? QStringLiteral("text") : QStringLiteral("picture");
    if (!prop.text.isEmpty())
        o["text"] = prop.text;
    if (!prop.media.isNull())
        o["media"] = prop.media.toString(QUuid::WithoutBraces);
    o["bold"] = prop.bold;
    o["fill"] = prop.fill;
    if (!o.contains("color"))
        o["color"] = prop.color;
    if (!o.contains("place"))
        o["place"] = placeName(prop.place);
    if (!o.contains("size"))
        o["size"] = prop.size;
    return o;
}

std::optional<Prop> propFromJson(const QJsonValue &json, QString *problem)
{
    QJsonObject o = json.toObject();
    Prop prop{.id = QUuid::fromString(o.value("id").toString()),
              .name = o.value("name").toString().trimmed(),
              .text = o.value("text").toString().trimmed(),
              .bold = o.value("bold").toBool(),
              .fill = o.value("fill").toBool(),
              .media = QUuid::fromString(o.value("media").toString())};
    const QString kind = o.value("kind").toString();
    if (kind == QLatin1String("picture"))
        prop.kind = PropKind::Picture;
    if (prop.id.isNull())
        *problem = QStringLiteral("it has no id");
    else if (prop.kind == PropKind::Text && kind != QLatin1String("text"))
        *problem = QStringLiteral("its kind \"%1\" isn't known").arg(kind);
    else
        *problem = propProblem(prop);
    if (!problem->isEmpty())
        return std::nullopt;

    QStringList unusable;
    if (const std::optional<QString> color = storedColor(o.value("color").toString()); color && !color->isEmpty()) {
        prop.color = *color;
        o.remove("color");
    } else if (o.contains("color")) {
        unusable << QStringLiteral("color");
    }
    if (const std::optional<PropPlace> place = placeFromName(o.value("place").toString())) {
        prop.place = *place;
        o.remove("place");
    } else if (o.contains("place")) {
        unusable << QStringLiteral("place");
    }
    if (const double size = o.value("size").toDouble(); usableSize(prop.kind, size)) {
        prop.size = size;
        o.remove("size");
    } else {
        prop.size = propSizes(prop.kind).usual;
        if (o.contains("size"))
            unusable << QStringLiteral("size");
    }
    if (!unusable.isEmpty())
        *problem = QStringLiteral("its %1 can't be used, so it has the usual one").arg(unusable.join(QStringLiteral(" and ")));
    for (const char *used : {"id", "name", "kind", "text", "bold", "fill", "media"})
        o.remove(QLatin1String(used));
    prop.extra = o;
    return prop;
}

const SavedListKind<Prop> &savedProps()
{
    static const SavedListKind<Prop> kind{{QStringLiteral("prop"), QStringLiteral("props"), propToJson, propFromJson},
                                          kPropsSetting};
    return kind;
}

QSizeF propSpace(double outputAspect)
{
    const double margin = kMargin * std::min(outputAspect, 1.0);   // of the output's height
    return {1 - 2 * margin / outputAspect, 1 - 2 * margin};
}

QRectF propFrame(PropPlace place, QSizeF box, double outputAspect)
{
    const QSizeF space = propSpace(outputAspect);
    const QSizeF size = box.boundedTo(space);
    const auto along = [](int third, double room, double length) {
        return (1 - room) / 2 + (room - length) * third / 2;
    };
    return {QPointF(along(int(place) % 3, space.width(), size.width()), along(int(place) / 3, space.height(), size.height())),
            size};
}

QRectF propPictureFrame(PropPlace place, double size, double pictureAspect, double outputAspect)
{
    if (!(pictureAspect > 0))
        return {};
    const QSizeF space = propSpace(outputAspect);
    const double tallness = outputAspect / pictureAspect;   // the frame's height over its width
    const double width = std::min({size, space.width(), space.height() / tallness});
    return propFrame(place, {width, width * tallness}, outputAspect);
}

} // namespace visualis

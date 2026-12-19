#include "service/servicejson.h"

#include "library/hexcolor.h"
#include "scripture/itempassage.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace visualis {

namespace {
constexpr int kVersion = 1;
QString idText(const QUuid &id) { return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces); }
QString time(const QDateTime &t) { return t.isValid() ? t.toUTC().toString(Qt::ISODateWithMs) : QString(); }
} // namespace

QJsonObject serviceItemToJson(const ServiceItem &it)
{
    return {
        {"id", idText(it.id)}, {"kind", kindName(it.kind)}, {"title", it.title}, {"ref", idText(it.ref)},
        {"arrangement", idText(it.arrangement)}, {"customSequence", QJsonArray::fromStringList(it.customSequence)},
        {"body", it.body}, {"servicePosition", it.servicePosition}, {"pcoItemId", it.pcoItemId},
        {"overrides", it.overrides}, {"importSnapshot", it.importSnapshot}, {"pcoRemoved", it.pcoRemoved},
        {"passage", it.passage}, {"color", it.color},
    };
}

ServiceItem serviceItemFromJson(const QJsonObject &i, QStringList *warnings)
{
    ServiceItem it;
    it.id = QUuid::fromString(i.value("id").toString());
    const QString kind = i.value("kind").toString();
    it.kind = kindFromName(kind).value_or(ServiceItem::Kind::Placeholder);
    if (!kindFromName(kind) && warnings)
        *warnings << QStringLiteral("\"%1\" has an unknown kind \"%2\"; it's a placeholder.").arg(i.value("title").toString(), kind);
    it.title = i.value("title").toString();
    it.ref = QUuid::fromString(i.value("ref").toString());
    it.arrangement = QUuid::fromString(i.value("arrangement").toString());
    for (const QJsonValue &label : i.value("customSequence").toArray())
        it.customSequence << label.toString();
    it.body = i.value("body").toString();
    it.servicePosition = i.value("servicePosition").toString();
    it.pcoItemId = i.value("pcoItemId").toString();
    it.overrides = i.value("overrides").toObject();
    it.importSnapshot = i.value("importSnapshot").toObject();
    it.pcoRemoved = i.value("pcoRemoved").toBool();
    it.passage = i.value("passage").toObject();
    const QString color = i.value("color").toString();
    const std::optional<QString> stored = storedColor(color);
    it.color = stored.value_or(QString());
    if (!stored && warnings)
        *warnings << QStringLiteral("\"%1\": dropped the color \"%2\".").arg(it.title, color);
    for (const QString &w : itempassage::trimToLimits(it.passage)) {   // a file or journal from elsewhere
        if (warnings)
            *warnings << QStringLiteral("\"%1\": %2").arg(it.title, w);
    }
    return it;
}

QByteArray serviceToJson(const Service &s)
{
    QJsonArray items;
    for (const ServiceItem &it : s.items)
        items.append(serviceItemToJson(it));
    QJsonArray removed;
    for (auto r = s.removedPcoItems.cbegin(); r != s.removedPcoItems.cend(); ++r)
        removed.append(QJsonObject{{"pcoItemId", r.key()}, {"importSnapshot", r.value()}});
    const QJsonObject o{
        {"format", "visualis-service"}, {"version", kVersion}, {"id", idText(s.id)}, {"title", s.title},
        {"date", s.date.isValid() ? s.date.toString(Qt::ISODate) : QString()}, {"pcoPlanId", s.pcoPlanId},
        {"pcoServiceTypeId", s.pcoServiceTypeId}, {"pcoPlanUrl", s.pcoPlanUrl}, {"lastImportedAt", time(s.lastImportedAt)},
        {"defaultBackground", s.defaultBackground.toString()},
        {"created", time(s.created)}, {"updated", time(s.updated)}, {"items", items},
        {"removedPcoItems", removed},
    };
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

ServiceJsonResult serviceFromJson(const QByteArray &json)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject())
        return {{}, QStringLiteral("not JSON: %1").arg(parseError.errorString()), {}};
    const QJsonObject o = doc.object();
    if (o.value("format").toString() != "visualis-service")
        return {{}, QStringLiteral("not a Visualis service file"), {}};
    if (o.value("version").toInt() > kVersion)
        return {{}, QStringLiteral("made by a newer Visualis"), {}};
    if (o.value("title").toString().trimmed().isEmpty())
        return {{}, QStringLiteral("the service has no title"), {}};

    ServiceJsonResult r;
    Service s;
    s.id = QUuid::fromString(o.value("id").toString());
    s.title = o.value("title").toString();
    s.date = QDate::fromString(o.value("date").toString(), Qt::ISODate);
    s.pcoPlanId = o.value("pcoPlanId").toString();
    s.pcoServiceTypeId = o.value("pcoServiceTypeId").toString();
    s.pcoPlanUrl = o.value("pcoPlanUrl").toString();
    s.lastImportedAt = QDateTime::fromString(o.value("lastImportedAt").toString(), Qt::ISODateWithMs);
    s.defaultBackground = backgroundFromString(o.value("defaultBackground").toString());
    s.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODateWithMs);
    s.updated = QDateTime::fromString(o.value("updated").toString(), Qt::ISODateWithMs);
    for (const QJsonValue &v : o.value("items").toArray())
        s.items << serviceItemFromJson(v.toObject(), &r.warnings);
    for (const QJsonValue &v : o.value("removedPcoItems").toArray()) {
        const QJsonObject x = v.toObject();
        s.removedPcoItems.insert(x.value("pcoItemId").toString(), x.value("importSnapshot").toObject());
    }
    r.service = s;
    return r;
}

} // namespace visualis

#include "service/servicestore.h"

#include "library/library.h"
#include "scripture/itempassage.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace visualis {

namespace {

QString key(const QUuid &id) { return id.isNull() ? QStringLiteral("") : id.toString(QUuid::WithoutBraces); }
QString text(const QString &s) { return s.isNull() ? QStringLiteral("") : s; }
QUuid uuid(const QVariant &v) { return QUuid::fromString(v.toString()); }
QString timestamp(const QDateTime &t) { return t.isValid() ? t.toUTC().toString(Qt::ISODateWithMs) : QStringLiteral(""); }
QDateTime fromTimestamp(const QVariant &v) { return QDateTime::fromString(v.toString(), Qt::ISODateWithMs); }

QString json(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString json(const QStringList &l) { return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(l)).toJson(QJsonDocument::Compact)); }
QJsonObject objectFrom(const QVariant &v) { return QJsonDocument::fromJson(v.toString().toUtf8()).object(); }

// The fields every ServiceSummary is read from, in the order summaryFrom reads them.
constexpr QLatin1StringView kSummaryColumns("id, title, date, pco_plan_id, default_background");

ServiceSummary summaryFrom(const QSqlQuery &q)
{
    return ServiceSummary{uuid(q.value(0)), q.value(1).toString(), QDate::fromString(q.value(2).toString(), Qt::ISODate),
                          !q.value(3).toString().isEmpty(), backgroundFromString(q.value(4).toString())};
}
QStringList listFrom(const QVariant &v)
{
    QStringList out;
    for (const QJsonValue &s : QJsonDocument::fromJson(v.toString().toUtf8()).array())
        out << s.toString();
    return out;
}

QString run(QSqlDatabase db, const QString &sql, const QVariantList &values)
{
    QSqlQuery q(db);
    if (!q.prepare(sql))
        return q.lastError().text();
    for (const QVariant &v : values)
        q.addBindValue(v);
    return q.exec() ? QString() : q.lastError().text();
}

bool songExists(QSqlDatabase db, const QUuid &id)
{
    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM song WHERE id = ?");
    q.addBindValue(key(id));
    return q.exec() && q.next();
}

bool presentationExists(QSqlDatabase db, const QUuid &id)
{
    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM presentation WHERE id = ?");
    q.addBindValue(key(id));
    return q.exec() && q.next();
}

// Turns each song or presentation item whose song or presentation is no longer in the library
// into a placeholder. The placeholder keeps the item's place and title, so the operator sees
// what's gone.
void markDeletedAsPlaceholders(QSqlDatabase db, Service &service)
{
    for (ServiceItem &it : service.items) {
        const bool deleted = (it.kind == ServiceItem::Kind::Song && !songExists(db, it.ref))
                             || (it.kind == ServiceItem::Kind::Presentation && !presentationExists(db, it.ref));
        if (!deleted)
            continue;
        it.kind = ServiceItem::Kind::Placeholder;
        it.ref = QUuid();
        it.arrangement = QUuid();
    }
}

} // namespace

ServiceStore::ServiceStore(Library &library)
    : m_library(library)
{
}

ServiceStore::Result ServiceStore::save(Service &service, Library::Transaction::Lock lock)
{
    Service s = service;   // a failed save leaves the caller's service as it was
    Library::Transaction tx(m_library, lock);
    if (!tx.ok())
        return {false, tx.error(), tx.busy()};
    if (Result r = prepare(s); !r.ok)
        return r;
    if (Result r = finish(s, tx, {}); !r.ok)
        return r;
    service = s;
    return {};
}

ServiceStore::Result ServiceStore::saveNewPlan(Service &service, const AlsoWrite &also)
{
    Service s = service;
    if (Result r = prepare(s); !r.ok)
        return r;
    Library::Transaction tx(m_library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, tx.error(), tx.busy()};
    // Under the lock, so the duplicate check holds until the commit.
    if (const auto existing = findByPcoPlan(s.pcoPlanId))
        return {false, QStringLiteral("This plan is already in the library as \"%1\".").arg(existing->title), false,
                existing->title};
    if (Result r = finish(s, tx, also); !r.ok)
        return r;
    service = s;
    return {};
}

// Checks the service and fills in what saving gives it (ids, timestamps). Reads only.
ServiceStore::Result ServiceStore::prepare(Service &s) const
{
    if (s.title.trimmed().isEmpty())
        return {false, QStringLiteral("A service needs a title.")};
    if (s.id.isNull())
        s.id = QUuid::createUuid();
    QSet<QUuid> itemIds;
    for (ServiceItem &item : s.items) {
        if (item.id.isNull())
            item.id = QUuid::createUuid();
        if (itemIds.contains(item.id))
            return {false, QStringLiteral("\"%1\" has two items with the same id.").arg(s.title)};
        itemIds.insert(item.id);
    }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (!s.created.isValid())
        s.created = now;
    s.updated = now;

    QSqlDatabase db = m_library.database();
    const QString serviceId = key(s.id);
    // An item id must not already belong to another service.
    for (const QUuid &id : std::as_const(itemIds)) {
        QSqlQuery q(db);
        q.prepare("SELECT 1 FROM service_item WHERE id = ? AND service_id <> ?");
        q.addBindValue(key(id));
        q.addBindValue(serviceId);
        if (q.exec() && q.next())
            return {false, QStringLiteral("\"%1\" uses an item that belongs to another service.").arg(s.title)};
    }

    return {};
}

// Writes a prepared service, inside a transaction. Returns why not.
QString ServiceStore::write(Service &s)
{
    QSqlDatabase db = m_library.database();
    const QString serviceId = key(s.id);
    QSet<QUuid> itemIds;
    for (const ServiceItem &item : std::as_const(s.items))
        itemIds.insert(item.id);
    QString err = run(db,
        "INSERT INTO service (id, title, date, pco_plan_id, pco_service_type_id, pco_plan_url, last_imported_at, default_background, "
        "created_at, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(id) DO UPDATE SET title = excluded.title, "
        "date = excluded.date, pco_plan_id = excluded.pco_plan_id, pco_service_type_id = excluded.pco_service_type_id, "
        "pco_plan_url = excluded.pco_plan_url, last_imported_at = excluded.last_imported_at, "
        "default_background = excluded.default_background, updated_at = excluded.updated_at",
        {serviceId, s.title, s.date.isValid() ? s.date.toString(Qt::ISODate) : QStringLiteral(""), text(s.pcoPlanId),
         text(s.pcoServiceTypeId), text(s.pcoPlanUrl), timestamp(s.lastImportedAt), text(s.defaultBackground.toString()),
         timestamp(s.created), timestamp(s.updated)});
    if (!err.isEmpty())
        return err;

    {
        QSqlQuery q(db);
        q.prepare("SELECT id, pco_item_id, import_snapshot, pco_removed FROM service_item WHERE service_id = ?");
        q.addBindValue(serviceId);
        q.exec();
        QSet<QString> stillThere;
        for (const ServiceItem &it : std::as_const(s.items))
            stillThere << it.pcoItemId;
        QList<QUuid> gone;
        while (q.next()) {
            if (itemIds.contains(uuid(q.value(0))))
                continue;
            gone << uuid(q.value(0));
            // Deleting an imported item is an edit a re-import must keep (#56). One Planning
            // Center already took out needs no record.
            const QString pcoId = q.value(1).toString();
            if (!pcoId.isEmpty() && q.value(3).toInt() == 0 && !stillThere.contains(pcoId)
                && !s.removedPcoItems.contains(pcoId))
                s.removedPcoItems.insert(pcoId, objectFrom(q.value(2)));
        }
        for (const QUuid &id : gone) {
            if (!(err = run(db, "DELETE FROM service_item WHERE id = ?", {key(id)})).isEmpty())
                return err;
        }
    }

    for (int i = 0; i < s.items.size(); ++i) {
        const ServiceItem &it = s.items[i];
        err = run(db,
            "INSERT INTO service_item (id, service_id, position, kind, title, ref_id, arrangement_id, custom_sequence, "
            "body, service_position, pco_item_id, overrides, import_snapshot, pco_removed, passage, color) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(id) DO UPDATE SET position = excluded.position, kind = excluded.kind, title = excluded.title, "
            "ref_id = excluded.ref_id, arrangement_id = excluded.arrangement_id, custom_sequence = excluded.custom_sequence, "
            "body = excluded.body, service_position = excluded.service_position, pco_item_id = excluded.pco_item_id, "
            "overrides = excluded.overrides, import_snapshot = excluded.import_snapshot, pco_removed = excluded.pco_removed, "
            "passage = excluded.passage, color = excluded.color",
            {key(it.id), serviceId, i, kindName(it.kind), text(it.title), key(it.ref), key(it.arrangement),
             json(it.customSequence), text(it.body), text(it.servicePosition), text(it.pcoItemId), json(it.overrides),
             json(it.importSnapshot), it.pcoRemoved ? 1 : 0, json(it.passage), text(it.color)});
        if (!err.isEmpty())
            return err;
    }

    if (!(err = run(db, "DELETE FROM service_removed_pco_item WHERE service_id = ?", {serviceId})).isEmpty())
        return err;
    for (auto r = s.removedPcoItems.cbegin(); r != s.removedPcoItems.cend(); ++r) {
        if (!(err = run(db, "INSERT INTO service_removed_pco_item (service_id, pco_item_id, import_snapshot) "
                            "VALUES (?, ?, ?)", {serviceId, r.key(), json(r.value())})).isEmpty())
            return err;
    }

    return {};
}

ServiceStore::Result ServiceStore::finish(Service &s, Library::Transaction &tx, const AlsoWrite &also)
{
    QString err = write(s);
    if (err.isEmpty() && also)
        err = also();
    if (err.isEmpty())
        err = tx.commit();
    if (err.isEmpty())
        return {};
    return {false, QStringLiteral("Couldn't save \"%1\": %2").arg(s.title, err)};
}

ServiceStore::Result ServiceStore::applyWithoutWaiting(const QUuid &id, const Decide &decide, Service *saved)
{
    Library::Transaction tx(m_library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, tx.error(), tx.busy()};
    // Read under the write lock: nothing can change it between here and the commit.
    const std::optional<Service> current = load(id);
    if (!current)
        return {false, QStringLiteral("The service is gone from the library.")};
    std::optional<Decision> d = decide(*current);
    if (!d)
        return {false, {}};
    Service s = d->service;
    if (Result r = prepare(s); !r.ok)
        return r;
    if (Result r = finish(s, tx, d->also); !r.ok)
        return r;
    if (saved)
        *saved = s;
    return {};
}

std::optional<Service> ServiceStore::load(const QUuid &id) const
{
    QSqlDatabase db = m_library.database();
    QSqlQuery q(db);
    q.prepare("SELECT title, date, pco_plan_id, pco_service_type_id, last_imported_at, created_at, updated_at, "
              "pco_plan_url, default_background FROM service WHERE id = ?");
    q.addBindValue(key(id));
    if (!q.exec() || !q.next())
        return std::nullopt;

    Service s;
    s.id = id;
    s.title = q.value(0).toString();
    s.date = QDate::fromString(q.value(1).toString(), Qt::ISODate);
    s.pcoPlanId = q.value(2).toString();
    s.pcoServiceTypeId = q.value(3).toString();
    s.lastImportedAt = fromTimestamp(q.value(4));
    s.created = fromTimestamp(q.value(5));
    s.updated = fromTimestamp(q.value(6));
    s.pcoPlanUrl = q.value(7).toString();
    s.defaultBackground = backgroundFromString(q.value(8).toString());

    QSqlQuery items(db);
    items.prepare("SELECT id, kind, title, ref_id, arrangement_id, custom_sequence, body, service_position, "
                  "pco_item_id, overrides, import_snapshot, pco_removed, passage, color FROM service_item WHERE service_id = ? "
                  "ORDER BY position");
    items.addBindValue(key(id));
    items.exec();
    while (items.next()) {
        ServiceItem it;
        it.id = uuid(items.value(0));
        it.kind = kindFromName(items.value(1).toString()).value_or(ServiceItem::Kind::Placeholder);
        it.title = items.value(2).toString();
        it.ref = uuid(items.value(3));
        it.arrangement = uuid(items.value(4));
        it.customSequence = listFrom(items.value(5));
        it.body = items.value(6).toString();
        it.servicePosition = items.value(7).toString();
        it.pcoItemId = items.value(8).toString();
        it.overrides = objectFrom(items.value(9));
        it.importSnapshot = objectFrom(items.value(10));
        it.pcoRemoved = items.value(11).toInt() != 0;
        // As stored, even past this build's caps: a later build may allow more, and trimming
        // here would delete its pasted text at the next save. Writes are capped instead.
        it.passage = objectFrom(items.value(12));
        it.color = items.value(13).toString();
        s.items << it;
    }
    markDeletedAsPlaceholders(db, s);
    QSqlQuery removed(db);
    removed.prepare("SELECT pco_item_id, import_snapshot FROM service_removed_pco_item WHERE service_id = ?");
    removed.addBindValue(key(id));
    removed.exec();
    while (removed.next())
        s.removedPcoItems.insert(removed.value(0).toString(), objectFrom(removed.value(1)));
    return s;
}

bool lostFromLibrary(const ServiceItem &item)
{
    return item.kind == ServiceItem::Kind::Placeholder && item.importSnapshot.isEmpty();
}

ServiceStore::Result ServiceStore::remove(const QUuid &id)
{
    QSqlQuery q(m_library.database());
    q.prepare("DELETE FROM service WHERE id = ?");
    q.addBindValue(key(id));
    const Library::WriteNow w = Library::writeNow(m_library.database(), q);
    if (!w.ok())
        return {false, w.busy() ? QStringLiteral("The library is in use by another program.") : w.error, w.busy()};
    if (w.rowsAffected == 0)
        return {false, QStringLiteral("That service is no longer in the library.")};
    return {};
}

QList<ServiceSummary> ServiceStore::list() const
{
    QList<ServiceSummary> out;
    QSqlQuery q(m_library.database());
    q.exec(QStringLiteral("SELECT %1 FROM service ORDER BY date DESC, title COLLATE NOCASE").arg(kSummaryColumns));
    while (q.next())
        out << summaryFrom(q);
    return out;
}

std::optional<QList<ServiceItem>> ServiceStore::readings(QDate from, QDate to) const
{
    QSqlQuery q(m_library.database());
    q.prepare(QStringLiteral("SELECT i.id, i.title, i.body, i.passage FROM service_item i JOIN service s ON s.id = i.service_id "
                             "WHERE i.kind = ? AND s.date BETWEEN ? AND ? ORDER BY s.date, s.id, i.position"));
    q.addBindValue(kindName(ServiceItem::Kind::Scripture));
    q.addBindValue(from.toString(Qt::ISODate));
    q.addBindValue(to.toString(Qt::ISODate));
    if (!q.exec())
        return std::nullopt;
    QList<ServiceItem> out;
    while (q.next()) {
        ServiceItem it;
        it.kind = ServiceItem::Kind::Scripture;
        it.id = uuid(q.value(0));
        it.title = q.value(1).toString();
        it.body = q.value(2).toString();
        it.passage = objectFrom(q.value(3));
        out << it;
    }
    if (q.lastError().isValid())
        return std::nullopt;
    return out;
}

std::optional<ServiceSummary> ServiceStore::findByPcoPlan(const QString &pcoPlanId) const
{
    if (pcoPlanId.isEmpty())
        return std::nullopt;
    QSqlQuery q(m_library.database());
    q.prepare(QStringLiteral("SELECT %1 FROM service WHERE pco_plan_id = ? ORDER BY created_at LIMIT 1").arg(kSummaryColumns));
    q.addBindValue(pcoPlanId);
    if (!q.exec() || !q.next())
        return std::nullopt;
    return summaryFrom(q);
}

std::optional<QStringList> ServiceStore::usingMacro(const QUuid &id) const
{
    QStringList out;
    if (id.isNull())
        return out;
    QSqlQuery q(m_library.database());
    // This searches the overrides as text. Nothing else in them can have the macro's id.
    if (!q.prepare("SELECT s.title FROM service s WHERE EXISTS ("
                   " SELECT 1 FROM service_item i WHERE i.service_id = s.id AND i.overrides LIKE '%' || ? || '%')"
                   " ORDER BY s.date DESC, s.title"))
        return std::nullopt;
    q.addBindValue(key(id));
    if (!q.exec())
        return std::nullopt;
    while (q.next())
        out << q.value(0).toString();
    if (q.lastError().isValid())   // a read that stopped part way
        return std::nullopt;
    return out;
}

} // namespace visualis

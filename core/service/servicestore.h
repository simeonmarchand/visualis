#pragma once

#include "library/library.h"
#include "service/service.h"

#include <QList>
#include <functional>
#include <optional>

namespace visualis {

struct ServiceSummary {
    QUuid id;
    QString title;
    QDate date;
};

// A service item found by global search (#160), with the service it's in.
struct ItemMatch {
    ServiceSummary service;
    QUuid itemId;
    QString title;
    ServiceItem::Kind kind = ServiceItem::Kind::Placeholder;
};

// Reads and writes services in a Library, like SongStore does songs: a service is saved
// whole, items in order, in one transaction.
class ServiceStore
{
public:
    explicit ServiceStore(Library &library);

    struct Result {
        bool ok = true;
        QString error;          // for the operator
        bool busy = false;      // NowOrBusy: another program holds the write lock; try again
        QString existing;       // saveNewPlan: the title of the service already made from the plan
    };

    // Saves the service and its items in their current order (reorder by reordering
    // `items` and saving). Gives new services and items ids and sets the timestamps. Items
    // no longer in the list are deleted. With NowOrBusy (the default, for the GUI thread) it
    // never waits for the write lock: if another program holds it, it fails at once with
    // `busy` set.
    Result save(Service &service, Library::Transaction::Lock lock = Library::Transaction::Lock::NowOrBusy);
    // Saves a service imported from a Planning Center plan, unless the library already has
    // one from that plan (then `existing` names it). The check and the save are one
    // transaction. It never waits for the write lock: if another program holds it, it fails
    // at once with `busy` set, so the caller can try again later without blocking (#76).
    // Writes the caller makes in the same transaction, after the service's: an error from it
    // rolls back the lot. Planning Center links on library songs, so they're saved with the
    // service that made them or not at all (#103 review, M6).
    using AlsoWrite = std::function<QString()>;
    Result saveNewPlan(Service &service, const AlsoWrite &also = {});
    // Changes a saved service as one step (#103 review): takes the write lock without waiting
    // (`busy` if another program has it), loads the service under it, and asks `decide` what
    // to save. With no decision, nothing is written and the result isn't ok, with no error;
    // the caller knows why. Otherwise the service is saved with `also`, and `saved` gets it
    // as saved.
    struct Decision {
        Service service;
        AlsoWrite also;
    };
    using Decide = std::function<std::optional<Decision>(const Service &current)>;
    Result applyWithoutWaiting(const QUuid &id, const Decide &decide, Service *saved = nullptr);
    // A song item whose song is no longer in the library comes back as a placeholder with
    // its title, so a service never points at nothing.
    std::optional<Service> load(const QUuid &id) const;
    // Deletes the service and its cascaded items with Library::writeNow so it never waits
    // on a lock. Not ok if the library is busy (`busy` set) or if there was no such service.
    Result remove(const QUuid &id);
    // Every service, newest date first, then by title.
    QList<ServiceSummary> list() const;
    // Items, in every service, whose title or text has every word of `query` (searchKey):
    // newest service first, then in service order. At most `limit` of them, and how many
    // matched in all. Nothing for an empty query. Never waits on another program's lock
    // (Library::writeNow); not ok, with nothing, if the read fails.
    struct ItemSearch {
        QList<ItemMatch> matches;
        int total = 0;
        bool ok = true;
    };
    ItemSearch searchItems(const QString &query, int limit) const;
    // The service imported from this Planning Center plan, if any (the first, if several).
    std::optional<ServiceSummary> findByPcoPlan(const QString &pcoPlanId) const;

private:
    Result prepare(Service &service) const;
    QString write(Service &service);
    // write(), then `also`, then commit `tx`. Anything that fails leaves `tx` to roll it all back.
    Result finish(Service &service, Library::Transaction &tx, const AlsoWrite &also);

    Library &m_library;
};

} // namespace visualis

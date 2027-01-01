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
    bool imported = false;        // made from a Planning Center plan, so it can be re-imported
    BackgroundRef defaultBackground;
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
    // A song or presentation item whose song or presentation is no longer in the library loads
    // as a placeholder with its title (#528), so no item in a service refers to a missing song or
    // presentation.
    std::optional<Service> load(const QUuid &id) const;
    // Deletes the service and its cascaded items with Library::writeNow so it never waits
    // on a lock. Not ok if the library is busy (`busy` set) or if there was no such service.
    Result remove(const QUuid &id);
    // Every service, newest date first, then by title.
    QList<ServiceSummary> list() const;
    // The Scripture items of the services dated `from` to `to`, each with only its id, title, body and passage.
    // Returns nothing when the read failed.
    std::optional<QList<ServiceItem>> readings(QDate from, QDate to) const;
    // The service imported from this Planning Center plan, if any (the first, if several).
    std::optional<ServiceSummary> findByPcoPlan(const QString &pcoPlanId) const;
    // Returns the titles of the services with an item that stores macro `id` for a slide (#604), newest first.
    // Includes an item whose slide is missing now, because the slide can come back. The delete dialog shows the
    // titles before the delete. Returns nothing when the read failed. A caller must not treat a failed read as
    // an unused macro.
    std::optional<QStringList> usingMacro(const QUuid &id) const;

private:
    Result prepare(Service &service) const;
    QString write(Service &service);
    // write(), then `also`, then commit `tx`. Anything that fails leaves `tx` to roll it all back.
    Result finish(Service &service, Library::Transaction &tx, const AlsoWrite &also);

    Library &m_library;
};

// Whether `item` is a placeholder that load() left for a deleted song or presentation. Such a
// placeholder didn't come from Planning Center, and it shows nothing because the song or
// presentation it showed isn't in the library. An item of a kind this build doesn't know also
// loads as this kind of placeholder. A placeholder from Planning Center is a plan note or a song
// not linked yet. A Planning Center placeholder whose song was deleted looks the same, so this
// function doesn't count it.
bool lostFromLibrary(const ServiceItem &item);

} // namespace visualis

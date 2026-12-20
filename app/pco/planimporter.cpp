#include "pco/planimporter.h"

#include "library/songlibrary.h"
#include "pco/pcoclient.h"
#include "pco/planningcenter.h"
#include "pco/reimport.h"
#include "pco/songlink.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QDate>
#include <QDateTime>
#include <QLoggingCategory>
#include <QTimer>

using namespace visualis;

namespace {
Q_LOGGING_CATEGORY(lcPlanImport, "visualis.pco.import")

template <typename T>
PcoResult<T> failure(const PcoError &error)
{
    PcoResult<T> r;
    r.error = error;
    return r;
}

template <typename T>
PcoResult<T> failure(PcoError::Kind kind, const QString &why)
{
    return failure<T>(PcoError{kind, 0, why});
}
} // namespace

PlanImporter::PlanImporter(QObject *parent)
    : QObject(parent)
{
}

PlanImporter::~PlanImporter() = default;

void PlanImporter::setPlanningCenter(PlanningCenter *pco)
{
    m_pco = pco;
}

void PlanImporter::setSongLibrary(SongLibrary *songs)
{
    if (m_songs)
        disconnect(m_songs, nullptr, this, nullptr);
    m_songs = songs;
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] { ++m_libraryChanges; });
}

void PlanImporter::setClient(std::unique_ptr<PcoClient> client)
{
    m_client = std::move(client);
}

PcoClient *PlanImporter::client()
{
    if (!m_client && m_pco) {
        QPointer<PlanningCenter> pco = m_pco;
        m_client = std::make_unique<PcoClient>(pco->network(), pco->baseUrl(), [pco]() -> std::unique_ptr<PcoAuthorizer> {
            return pco ? pco->authorizer() : nullptr;
        });
    }
    return m_client.get();
}

QVariantList PlanImporter::serviceTypes() const
{
    QVariantList out;
    for (const PcoServiceType &t : m_types)
        out << QVariantMap{{"id", t.id}, {"name", t.name}};
    return out;
}

QVariantList PlanImporter::plans() const
{
    QVariantList out;
    for (const PcoPlan &p : m_plans) {
        const QString title = !p.title.trimmed().isEmpty() ? p.title.trimmed() : p.seriesTitle.trimmed();
        out << QVariantMap{{"id", p.id}, {"label", title.isEmpty() ? p.dates : p.dates + QStringLiteral(" · ") + title},
                           {"dates", p.dates}, {"title", title}, {"itemsCount", p.itemsCount},
                           {"url", p.planningCenterUrl.toString()}};
    }
    return out;
}

void PlanImporter::begin()
{
    if (m_pending++ == 0)
        emit busyChanged();
}

void PlanImporter::end()
{
    if (--m_pending == 0)
        emit busyChanged();
}

void PlanImporter::setStatus(const QString &status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void PlanImporter::loadServiceTypes()
{
    PcoClient *pco = client();
    if (!pco) {
        setStatus(tr("Sign in to Planning Center first."));
        return;
    }
    begin();
    setStatus(tr("Reading service types…"));
    pco->serviceTypes([this](PcoResult<QList<PcoServiceType>> r) {
        end();
        if (!r.ok()) {
            setStatus(r.error.message);
            return;
        }
        m_types = r.value;
        emit serviceTypesChanged();
        setStatus(m_types.isEmpty() ? tr("This Planning Center account has no service types.") : QString());
    });
}

void PlanImporter::loadPlans(const QString &serviceTypeId)
{
    PcoClient *pco = client();
    if (!pco) {
        setStatus(tr("Sign in to Planning Center first."));
        return;
    }
    const int request = ++m_plansRequest;
    m_plans.clear();
    emit plansChanged();
    begin();
    setStatus(tr("Reading plans…"));
    pco->futurePlans(serviceTypeId, [this, request](PcoResult<QList<PcoPlan>> r) {
        end();
        if (request != m_plansRequest)
            return;   // the operator picked another type (or the same one again) meanwhile
        if (!r.ok()) {
            setStatus(r.error.message);
            return;
        }
        m_plans = plansForPicker(r.value, QDate::currentDate());
        emit plansChanged();
        setStatus(m_plans.isEmpty() ? tr("No upcoming plans for this service type.") : QString());
    });
}

void PlanImporter::importPlan(const QString &serviceTypeId, const QString &planId)
{
    PcoClient *pco = client();
    if (!pco) {
        setStatus(tr("Sign in to Planning Center first."));
        return;
    }
    if (!m_songs || !m_songs->library()) {
        setStatus(tr("The library isn't open, so there's nowhere to save the service."));
        return;
    }
    if (const auto existing = ServiceStore(*m_songs->library()).findByPcoPlan(planId)) {
        startReimport(existing->id, /*openAfter=*/true);   // update it, keeping the operator's work
        return;
    }

    PcoServiceType type{serviceTypeId, {}};
    for (const PcoServiceType &t : std::as_const(m_types)) {
        if (t.id == serviceTypeId)
            type = t;
    }
    begin();
    setStatus(tr("Importing…"));
    // Both reads, then one save: a failure part way leaves the library untouched.
    const int library = m_libraryChanges;
    readPlan(pco, serviceTypeId, planId, [this, type, library](const PcoResult<PlanRead> &read) {
        end();
        if (!read.ok())
            setStatus(read.error.message);
        else
            save(type, read.value.plan, read.value.items, library);
    });
}

void PlanImporter::readPlan(PcoClient *pco, const QString &typeId, const QString &planId,
                            const std::function<void(PcoResult<PlanRead>)> &read)
{
    QPointer<PlanImporter> self(this);
    pco->plan(typeId, planId, [self, pco, typeId, planId, read](PcoResult<PcoPlan> plan) {
        if (!self)
            return;
        if (!plan.ok())
            return read(failure<PlanRead>(plan.error));
        pco->planItems(typeId, planId, [self, read, plan = plan.value](PcoResult<PcoPlanItems> items) {
            if (!self)
                return;
            if (!items.ok())
                return read(failure<PlanRead>(items.error));
            PcoResult<PlanRead> r;
            r.value = {plan, items.value};
            read(r);
        });
    });
}

void PlanImporter::save(const PcoServiceType &type, const PcoPlan &plan, const PcoPlanItems &items, int library)
{
    PlanImport r = serviceFromPlan(type, plan, items, QDateTime::currentDateTimeUtc());
    if (r.service.items.isEmpty()) {
        // Nothing to run, and saving it would block a retry (a plan is imported once).
        QString why = tr("Nothing was imported: Planning Center sent no items for this plan that could be read.");
        if (!r.notes.isEmpty())
            why += QLatin1Char(' ') + r.notes.join(QLatin1Char(' '));
        qCWarning(lcPlanImport).noquote() << "plan import failed:" << r.service.title << "-" << why;
        setStatus(why);
        return;
    }
    // Songs the library is sure of become song items (#55); the rest wait for the operator.
    // Reading songs never waits on another program's write lock (WAL), so it's done once,
    // before the first attempt to save.
    // trySave() reports a closed or switched library; link only into the one imported into.
    // The songs' Planning Center links are saved after the service, never before it: a
    // service that isn't saved leaves the library as it was.
    SongLinkReport links;
    if (library == m_libraryChanges && m_songs && m_songs->library())
        links = linkSongs(r.service, SongStore(*m_songs->library()));
    begin();
    const QString title = r.service.title;
    whileBusy(QDeadlineTimer(m_lockWaitLimitMs), [this, r, links, library] { return trySave(r, links, library); },
              [this, title] {
                  end();
                  const QString why = tr("Couldn't save \"%1\": another program kept the library busy. Nothing was imported; "
                                         "try again.").arg(title);
                  qCWarning(lcPlanImport).noquote() << why;
                  setStatus(why);
              });
}

void PlanImporter::whileBusy(QDeadlineTimer deadline, const std::function<bool()> &attempt,
                             const std::function<void()> &gaveUp)
{
    if (attempt())
        return;
    // Another program has the library locked. Try again shortly rather than wait here, which
    // would hold up the operator window and the outputs; never past the deadline.
    const qint64 left = deadline.remainingTime();
    if (left <= 0)
        return gaveUp();
    setStatus(tr("Waiting for the library: another program is using it…"));
    QTimer::singleShot(int(qMin<qint64>(kLockRetryMs, left)), this, [this, deadline, attempt, gaveUp] {
        if (deadline.hasExpired())
            gaveUp();
        else
            whileBusy(deadline, attempt, gaveUp);
    });
}

bool PlanImporter::trySave(const PlanImport &r, const SongLinkReport &links, int library)
{
    if (library != m_libraryChanges) {
        end();
        setStatus(tr("\"%1\" wasn't imported: another library was opened while it was being imported. Import "
                     "it again to put it in this one.").arg(r.service.title));
        return true;
    }
    if (!m_songs || !m_songs->library()) {
        end();
        setStatus(tr("The library isn't open, so there's nowhere to save the service."));
        return true;
    }
    // The duplicate-plan check is part of the save's transaction: the same plan may have
    // been imported while this one was reading.
    QStringList unlinkedSongs;
    Service service = r.service;
    const ServiceStore::Result saved =
        ServiceStore(*m_songs->library()).saveNewPlan(service, linkWrites(links.songs, &unlinkedSongs));
    if (saved.busy)
        return false;
    end();
    if (!saved.ok) {
        qCWarning(lcPlanImport).noquote() << "plan import failed:" << service.title << "-" << saved.error;
        setStatus(saved.error);
        return true;
    }
    const qsizetype n = service.items.size();
    QString status = n == 1 ? tr("Imported \"%1\": 1 item.").arg(service.title)
                            : tr("Imported \"%1\": %2 items.").arg(service.title, QString::number(n));
    if (const QString songs = links.summary(); !songs.isEmpty())
        status += QLatin1Char(' ') + songs;
    status += linkNotes(links, unlinkedSongs);
    if (const QStringList notes = r.notes + unreadReferenceNotes(service); !notes.isEmpty())
        status += QLatin1Char(' ') + notes.join(QLatin1Char(' '));
    qCInfo(lcPlanImport).noquote() << status;
    setStatus(status);
    emit imported(service.id.toString(QUuid::WithoutBraces), service.title);
    return true;
}


namespace {

QString changeKindName(ReimportChange::Kind k)
{
    using K = ReimportChange::Kind;
    switch (k) {
    case K::Added: return QStringLiteral("added");
    case K::Removed: return QStringLiteral("removed");
    case K::Restored: return QStringLiteral("restored");
    case K::Moved: return QStringLiteral("moved");
    case K::Changed: return QStringLiteral("changed");
    case K::KeptEdit: return QStringLiteral("keptEdit");
    case K::KeptPosition: return QStringLiteral("keptPosition");
    case K::Relink: return QStringLiteral("relink");
    case K::ChangedButDeleted: return QStringLiteral("changedButDeleted");
    case K::Unreadable: return QStringLiteral("unreadable");
    case K::Linked: return QStringLiteral("linked");
    }
    return {};
}

} // namespace

QString PlanImporter::reimportServiceId() const
{
    return m_reimport ? m_reimport->serviceId.toString(QUuid::WithoutBraces) : QString();
}

QVariantList PlanImporter::reimportChanges() const
{
    QVariantList list;
    if (!m_reimport)
        return list;
    for (const ReimportChange &c : m_reimport->shown.changes) {
        list.append(QVariantMap{{"kind", changeKindName(c.kind)}, {"title", c.title}, {"field", c.field},
                                {"detail", c.detail}, {"pcoItemId", c.pcoItemId}});
    }
    return list;
}

QString PlanImporter::reimportSummary() const { return m_reimport ? m_reimport->shown.summary() : QString(); }

bool PlanImporter::reimportNeedsSave() const { return m_reimport && m_reimport->shown.needsSave(); }

void PlanImporter::reimport(const QString &serviceId)
{
    startReimport(QUuid::fromString(serviceId), /*openAfter=*/false);
}

PcoResult<Service> PlanImporter::importedService(const QUuid &id)
{
    if (!client())
        return failure<Service>(PcoError::NotSignedIn, tr("Sign in to Planning Center first."));
    if (!m_songs || !m_songs->library())
        return failure<Service>(PcoError::Other, tr("The library isn't open."));
    std::optional<Service> service = ServiceStore(*m_songs->library()).load(id);
    if (!service || service->pcoPlanId.isEmpty())
        return failure<Service>(PcoError::Other, tr("This service wasn't imported from Planning Center."));
    PcoResult<Service> r;
    r.value = std::move(*service);
    return r;
}

void PlanImporter::readFreshPlan(const Service &service, const std::function<void(PcoResult<PlanImport>)> &done)
{
    const int library = m_libraryChanges;
    const QString typeId = service.pcoServiceTypeId;
    readPlan(client(), typeId, service.pcoPlanId, [this, typeId, library, done](const PcoResult<PlanRead> &read) {
        if (!read.ok())
            return done(failure<PlanImport>(read.error));
        if (library != m_libraryChanges) {
            return done(failure<PlanImport>(PcoError::Other,
                                            tr("Another library was opened while the plan was being read.")));
        }
        PcoResult<PlanImport> fresh;
        fresh.value = serviceFromPlan({typeId, {}}, read.value.plan, read.value.items, QDateTime::currentDateTimeUtc());
        if (fresh.value.service.items.isEmpty()) {
            // This is most likely a read that went wrong. Merging it would mark every item as removed.
            return done(failure<PlanImport>(PcoError::Other,
                                            tr("Planning Center sent no items for this plan that could be read.")));
        }
        done(fresh);
    });
}

void PlanImporter::startReimport(const QUuid &id, bool openAfter)
{
    const PcoResult<Service> service = importedService(id);
    if (!service.ok()) {
        setStatus(service.error.message);
        return;
    }
    cancelReimport();
    const int request = ++m_reimportRequest;
    const int library = m_libraryChanges;
    begin();
    setStatus(tr("Reading \"%1\" from Planning Center…").arg(service.value.title));
    readFreshPlan(service.value, [this, id, request, library, openAfter](const PcoResult<PlanImport> &fresh) {
        end();
        if (request != m_reimportRequest)
            return;   // cancelled, or asked again since
        if (fresh.ok())
            offerReimport(id, fresh.value, library, openAfter);
        else if (library != m_libraryChanges)
            setStatus(fresh.error.message + QLatin1Char(' ') + tr("Update the service again from that library."));
        else
            setStatus(fresh.error.message + QLatin1Char(' ') + tr("Nothing was changed."));
    });
}

void PlanImporter::comparePlan(const QUuid &serviceId, const std::function<void(PcoResult<ReimportProposal>)> &done)
{
    const PcoResult<Service> service = importedService(serviceId);
    if (!service.ok())
        return done(failure<ReimportProposal>(service.error));
    readFreshPlan(service.value, [this, serviceId, done](const PcoResult<PlanImport> &fresh) {
        done(fresh.ok() ? propose(serviceId, fresh.value, {}) : failure<ReimportProposal>(fresh.error));
    });
}

PcoResult<ReimportProposal> PlanImporter::propose(const QUuid &serviceId, const PlanImport &fresh,
                                                  const QSet<QString> &addBack) const
{
    const std::optional<Service> local = m_songs && m_songs->library()
                                             ? ServiceStore(*m_songs->library()).load(serviceId) : std::nullopt;
    if (!local)
        return failure<ReimportProposal>(PcoError::Other, tr("The service is gone from the library."));
    PcoResult<ReimportProposal> r;
    r.value = proposeReimport(*local, fresh, addBack, SongStore(*m_songs->library()));
    return r;
}

void PlanImporter::show(PendingReimport pending)
{
    PcoResult<ReimportProposal> shown = propose(pending.serviceId, pending.fresh, pending.addBack);
    if (!shown.ok()) {
        setStatus(shown.error.message);
        return;
    }
    pending.shown = std::move(shown.value);
    m_reimport = std::move(pending);
    setStatus(m_reimport->notice.isEmpty() ? reimportSummary() : m_reimport->notice);
    emit reimportChanged();
}

void PlanImporter::offerReimport(const QUuid &serviceId, const PlanImport &fresh, int library, bool openAfter)
{
    show(PendingReimport{serviceId, fresh, library, {}, {}, {}, openAfter});
}

void PlanImporter::setReimportAddBack(const QStringList &pcoItemIds)
{
    if (!m_reimport)
        return;
    PendingReimport pending = *m_reimport;
    pending.addBack = QSet<QString>(pcoItemIds.cbegin(), pcoItemIds.cend());
    show(std::move(pending));
}

bool PlanImporter::applyReimport()
{
    if (!m_reimport)
        return false;
    begin();
    const int request = m_reimportRequest;
    whileBusy(QDeadlineTimer(m_lockWaitLimitMs), [this, request] { return tryApply(request); },
              [this, request] {
                  end();
                  if (!m_reimport || request != m_reimportRequest)
                      return;   // cancelled meanwhile
                  m_reimport.reset();
                  emit reimportChanged();
                  const QString why = tr("Couldn't update the service: another program kept the library busy. Nothing was "
                                         "changed; try again.");
                  qCWarning(lcPlanImport).noquote() << why;
                  setStatus(why);
              });
    return true;
}

bool PlanImporter::tryApply(int request)
{
    const auto stop = [this](const QString &status) {
        end();
        setStatus(status);
        if (m_reimport) {
            m_reimport.reset();
            emit reimportChanged();
        }
        return true;
    };
    if (!m_reimport || request != m_reimportRequest) {
        end();   // cancelled, or another re-import started
        return true;
    }
    if (m_reimport->library != m_libraryChanges || !m_songs || !m_songs->library())
        return stop(tr("Nothing was updated: another library was opened. Update the service again from that library."));

    // The diff is worked out again under the write lock, from the service as saved: only if
    // it's the one the operator saw is it saved.
    ServiceStore store(*m_songs->library());
    SongStore songs(*m_songs->library());
    const PendingReimport pending = *m_reimport;
    std::optional<ReimportProposal> changed;
    ReimportProposal applied;
    QStringList missing;
    Service saved;
    const ServiceStore::Result result = store.applyWithoutWaiting(
        pending.serviceId,
        [&](const Service &current) -> std::optional<ServiceStore::Decision> {
            ReimportProposal now = proposeReimport(current, pending.fresh, pending.addBack, songs);
            if (now != pending.shown) {
                changed = std::move(now);
                return std::nullopt;
            }
            applied = std::move(now);
            return ServiceStore::Decision{applied.merge.service, linkWrites(applied.links.songs, &missing)};
        },
        &saved);
    if (result.busy)
        return false;
    if (changed) {
        // Nothing saved: show what applying would do now, for the operator to approve again.
        end();
        m_reimport->shown = std::move(*changed);
        m_reimport->notice = tr("The service changed while the update was open. This is what applying would do now.");
        setStatus(m_reimport->notice);
        emit reimportChanged();
        return true;
    }
    if (!result.ok) {
        qCWarning(lcPlanImport).noquote() << "plan update failed:" << result.error;
        return stop(result.error);
    }
    const QString summary = tr("Updated \"%1\" from Planning Center. %2").arg(saved.title, applied.summary())
                            + linkNotes(applied.links, missing);
    qCInfo(lcPlanImport).noquote() << summary;
    stop(summary);
    emit reimported(saved.id.toString(QUuid::WithoutBraces), pending.openAfter);
    return true;
}

QString PlanImporter::linkNotes(const SongLinkReport &links, const QStringList &missing)
{
    QString notes;
    for (const QString &gap : links.unmatched)
        notes += QLatin1Char(' ') + tr("No group for %1.").arg(gap);
    if (!missing.isEmpty())
        notes += QLatin1Char(' ')
                 + tr("Couldn't remember the Planning Center link for %1: it's gone from the library.")
                       .arg(missing.join(QStringLiteral(", ")));
    return notes;
}

std::function<QString()> PlanImporter::linkWrites(const QList<Song> &linked, QStringList *missing)
{
    if (linked.isEmpty() || !m_songs || !m_songs->library())
        return {};
    Library *library = m_songs->library();
    return [library, linked, missing] {
        SongStore songs(*library);
        for (const Song &song : linked) {
            // Only a song that's gone is skipped: the link would only have saved matching it
            // again next time. Anything else rolls the whole save back (#103 review).
            if (!songs.load(song.id)) {
                if (missing)
                    *missing << song.title;
                continue;
            }
            if (const SongStore::Result r = songs.updatePcoLink(song); !r.ok)
                return r.error;
        }
        return QString();
    };
}

void PlanImporter::cancelReimport()
{
    ++m_reimportRequest;   // an answer still on its way is dropped
    if (!m_reimport)
        return;
    m_reimport.reset();
    emit reimportChanged();
}

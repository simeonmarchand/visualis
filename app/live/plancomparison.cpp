#include "live/plancomparison.h"

#include "library/servicelist.h"
#include "pco/planimporter.h"

using visualis::PlanCheck;

PlanComparison::PlanComparison(ServiceList *services, PlanImporter *importer, QObject *parent)
    : QObject(parent), m_services(services), m_importer(importer), m_serviceId(services->openId())
{
    connect(services, &ServiceList::serviceChanged, this, [this] {
        if (!m_services || m_services->openId() == m_serviceId)
            return;
        m_serviceId = m_services->openId();
        ++m_request;
        set(PlanCheck::Compared::NotYet);
    });
    connect(importer, &PlanImporter::reimported, this, [this](const QString &serviceId) {
        if (serviceId == m_serviceId && m_compared != PlanCheck::Compared::NotYet)
            compare(serviceId);
    });
}

void PlanComparison::run()
{
    if (m_services && m_services->openImported())
        compare(m_services->openId());
}

void PlanComparison::compare(const QString &serviceId)
{
    if (!m_importer)
        return;
    m_serviceId = serviceId;
    const int request = ++m_request;
    set(PlanCheck::Compared::Comparing);
    QPointer<PlanComparison> self(this);
    m_importer->comparePlan(QUuid::fromString(serviceId),
                            [self, request](visualis::PcoResult<visualis::ReimportProposal> answer) {
                                if (!self || request != self->m_request)
                                    return;
                                if (answer.ok())
                                    self->set(PlanCheck::Compared::Done, answer.value.changes);
                                else
                                    self->set(PlanCheck::Compared::Failed, {}, answer.error.message);
                            });
}

void PlanComparison::set(PlanCheck::Compared compared, const QList<visualis::ReimportChange> &changes,
                         const QString &why)
{
    m_compared = compared;
    m_changes = changes;
    m_why = why;
    emit changed();
}

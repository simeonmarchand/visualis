#include "live/plancomparison.h"

#include "library/servicelist.h"
#include "pco/planimporter.h"

using State = visualis::PlanCheck::Comparison::State;

PlanComparison::PlanComparison(ServiceList *services, PlanImporter *importer, QObject *parent)
    : QObject(parent), m_services(services), m_importer(importer), m_serviceId(services->openId())
{
    connect(services, &ServiceList::serviceChanged, this, [this] {
        if (!m_services)
            return;
        m_answered.invalidate();   // an edit here can change what the plan's update would do
        if (m_services->openId() == m_serviceId)
            return;
        m_serviceId = m_services->openId();
        ++m_request;
        set({});
    });
    connect(importer, &PlanImporter::reimported, this, [this](const QString &serviceId) {
        if (serviceId == m_serviceId && m_comparison.state != State::NotYet)
            compare();
    });
}

void PlanComparison::run()
{
    if (m_services && m_services->openImported() && m_comparison.state != State::Comparing)
        compare();
}

void PlanComparison::runUnlessFresh()
{
    if (m_comparison.state == State::Done && m_answered.isValid() && m_answered.elapsed() < m_freshMs)
        return;
    run();
}

void PlanComparison::compare()
{
    if (!m_importer)
        return;
    const int request = ++m_request;
    set({State::Comparing, {}, {}});
    QPointer<PlanComparison> self(this);
    m_importer->comparePlan(QUuid::fromString(m_serviceId),
                            [self, request](const visualis::PcoResult<visualis::ReimportProposal> &answer) {
                                if (!self || request != self->m_request)
                                    return;
                                if (!answer.ok()) {
                                    self->set({State::Failed, {}, answer.error.message});
                                    return;
                                }
                                self->m_answered.start();
                                self->set({State::Done, answer.value.merge.changes, {},
                                           QDateTime::currentDateTime()});
                            });
}

void PlanComparison::set(visualis::PlanCheck::Comparison comparison)
{
    m_comparison = std::move(comparison);
    emit changed();
}

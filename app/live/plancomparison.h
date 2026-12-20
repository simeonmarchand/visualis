#pragma once

#include "live/preservicecheck.h"

#include <QObject>
#include <QPointer>
#include <QString>

class PlanImporter;
class ServiceList;

// The pre-service check's comparison of the open service with its Planning Center plan (#546).
// run() reads the plan in the background through PlanImporter; the answer is kept for the service
// that was open, and dropped if another service opens or the check runs again first. Applying an
// update from Planning Center to the service compares it again.
class PlanComparison : public QObject
{
    Q_OBJECT

public:
    PlanComparison(ServiceList *services, PlanImporter *importer, QObject *parent = nullptr);

    // Compares the open service with its plan, if it was imported from Planning Center.
    void run();

    visualis::PlanCheck::Compared compared() const { return m_compared; }
    // Done: what Update from Planning Center would show.
    QList<visualis::ReimportChange> changes() const { return m_changes; }
    // Failed: why the plan wasn't compared.
    QString why() const { return m_why; }

signals:
    void changed();

private:
    void compare(const QString &serviceId);
    void set(visualis::PlanCheck::Compared compared, const QList<visualis::ReimportChange> &changes = {},
             const QString &why = {});

    QPointer<ServiceList> m_services;
    QPointer<PlanImporter> m_importer;
    QString m_serviceId;   // the open service the state is for
    int m_request = 0;     // only the latest comparison's answer is kept
    visualis::PlanCheck::Compared m_compared = visualis::PlanCheck::Compared::NotYet;
    QList<visualis::ReimportChange> m_changes;
    QString m_why;
};

#pragma once

#include "live/preservicecheck.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>

class PlanImporter;
class ServiceList;

// The pre-service check's comparison of the open service with its Planning Center plan (#546).
// run() reads the plan in the background through PlanImporter; the answer is kept for the service
// that was open, and dropped if another service opens first. Applying an update from Planning
// Center to the service compares it again.
class PlanComparison : public QObject
{
    Q_OBJECT

public:
    PlanComparison(ServiceList *services, PlanImporter *importer, QObject *parent = nullptr);

    // Compares the open service with its plan, if it was imported from Planning Center. Each
    // comparison reads the whole plan against the operator's rate limit, so not while one is
    // running, nor within kFreshMs of an answer.
    void run();
    static constexpr int kFreshMs = 30'000;
    void setFreshMs(int ms) { m_freshMs = ms; }   // for tests

    const visualis::PlanCheck::Comparison &comparison() const { return m_comparison; }

signals:
    void changed();

private:
    void compare();
    void set(visualis::PlanCheck::Comparison comparison);

    QPointer<ServiceList> m_services;
    QPointer<PlanImporter> m_importer;
    QString m_serviceId;   // the open service the comparison is for
    int m_request = 0;     // only the latest comparison's answer is kept
    visualis::PlanCheck::Comparison m_comparison;
    QElapsedTimer m_answered;   // since the last Done
    int m_freshMs = kFreshMs;
};

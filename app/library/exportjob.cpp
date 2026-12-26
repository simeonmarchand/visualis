#include "library/exportjob.h"

#include <QDesktopServices>

void ExportJob::showFolder() const
{
    if (!m_state.folder.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_state.folder));
}

QString ExportJob::summary() const
{
    if (running())
        return tr("%1: %2").arg(m_state.title, m_state.report);
    if (!needsLook())
        return tr("%1.").arg(m_state.title);
    return m_state.status == Status::Done ? tr("%1, but %2. See Details.").arg(m_state.title, m_state.leftOut)
                                    : tr("%1. See Details.").arg(m_state.title);
}

void ExportJob::set(const State &state)
{
    m_state = state;
    emit reportChanged();
    emit statusChanged();
}

void ExportJob::setCancelled()
{
    set({.status = Status::Cancelled, .title = tr("Export cancelled"), .report = tr("The export was cancelled.")});
}

void ExportJob::setFailed(const QString &report)
{
    set({.status = Status::Failed, .title = tr("Export failed"), .report = report});
}

void ExportJob::setReport(const QString &report)
{
    m_state.report = report;
    emit reportChanged();
}

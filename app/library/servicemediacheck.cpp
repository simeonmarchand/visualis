#include "library/servicemediacheck.h"

#include "library/mediapreflight.h"
#include "live/preflight.h"

using namespace visualis;

ServiceMediaCheck::ServiceMediaCheck(std::function<MediaSnapshot()> snapshot, QObject *parent)
    : QObject(parent)
    , m_preflight(new MediaPreflight(std::move(snapshot), this))
{
    connect(m_preflight, &MediaPreflight::changed, this, &ServiceMediaCheck::finish);
    connect(m_preflight, &MediaPreflight::foundInCloud, this, &ServiceMediaCheck::foundInCloud);
}

void ServiceMediaCheck::setDecode(MediaDecode decode)
{
    m_preflight->setDecode(std::move(decode));
}

void ServiceMediaCheck::setNeedsDownload(NeedsDownload needsDownload)
{
    m_preflight->setNeedsDownload(std::move(needsDownload));
}

void ServiceMediaCheck::check(const Service &service, const QList<LiveItem> &items)
{
    m_checking = true;
    m_id = service.id;
    m_title = service.title;
    m_items = items;
    m_defaultBackground = service.defaultBackground;
    emit started(checkingLine(m_title));
    m_preflight->verify(preflightAssets(m_items, m_defaultBackground));
}

void ServiceMediaCheck::cancel(const QUuid &id)
{
    if (!m_checking || (!id.isNull() && id != m_id))
        return;
    m_checking = false;
    m_preflight->forget();
    emit cancelled();
}

void ServiceMediaCheck::finish()
{
    if (!m_checking || m_preflight->checking())
        return;
    m_checking = false;
    emit reported(resultLine(m_title, foundText(m_items, m_defaultBackground, m_preflight->checks())));
}

QString ServiceMediaCheck::foundText(const QList<LiveItem> &items, const BackgroundRef &serviceDefault,
                                     const MediaChecks &checks)
{
    QStringList lines{preflightSummary(items, serviceDefault, checks), preflightWaiting(items, serviceDefault, checks)};
    lines.removeAll(QString());
    return lines.join(u' ');
}

QString ServiceMediaCheck::checkingLine(const QString &title)
{
    return tr("Checking the media in \"%1\"…").arg(title);
}

QString ServiceMediaCheck::resultLine(const QString &title, const QString &found)
{
    return found.isEmpty() ? tr("Checked the media in \"%1\": nothing is missing or damaged.").arg(title)
                           : tr("Checked the media in \"%1\": %2").arg(title, found);
}

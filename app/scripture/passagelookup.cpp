#include "scripture/passagelookup.h"

#include "library/servicelist.h"
#include "live/livestate.h"
#include "scripture/biblelibrary.h"
#include "scripture/expansion.h"
#include "scripture/reference.h"

#include <QQmlEngine>
#include <QSettings>

using namespace visualis;

namespace {

const QString kHistoryKey = QStringLiteral("scripture/lookupHistory");

} // namespace

PassageLookup::PassageLookup(ServiceList *services, LiveState *live, BibleLibrary *bibles, QObject *parent)
    : QObject(parent), m_services(services), m_live(live)
{
    if (services)
        connect(services, &ServiceList::selectionChanged, this, &PassageLookup::changed);
    if (bibles)   // the previews; what's on screen stays, as a live reading does
        connect(bibles, &BibleLibrary::changed, this, &PassageLookup::changed);
}

PassageLookup *PassageLookup::create(QQmlEngine *qml, QJSEngine *)
{
    return new PassageLookup(qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                             qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                             qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary"));
}

bool PassageLookup::show(const QString &reference)
{
    if (!m_services || !m_live)
        return false;
    const ReadReference read = readReference(reference);
    if (!read.ok()) {
        m_services->setReport(tr("Nothing was shown: %1").arg(read.error));
        return false;
    }
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Scripture;
    setReadingReference(item, read);
    QString refusal;
    const LiveItem live = render(item, &refusal);
    if (!refusal.isEmpty()) {
        m_services->setReport(tr("Nothing was shown: %1").arg(refusal));
        return false;
    }
    if (!m_live->show(live))   // LiveState says why itself (refused)
        return false;
    // A reading in a service keeps these on its item. A looked-up passage has no item.
    if (!live.warnings.isEmpty())
        m_services->setReport(live.warnings.join(QLatin1Char(' ')));
    remember(item.title, item.body);
    m_item = item;
    m_services->showPassage();
    emit changed();
    return true;
}

LiveItem PassageLookup::render(const ServiceItem &item, QString *refusal) const
{
    LiveItem live = m_services->expandReading(item).live;
    if (!refusal)
        return live;
    if (!live.error.isEmpty())
        *refusal = live.error;
    else if (live.slides.isEmpty())   // live with no slide, the screen would go blank
        *refusal = live.warnings.isEmpty() ? tr("%1 has no text to show.").arg(item.title)
                                           : live.warnings.join(QLatin1Char(' '));
    return live;
}

bool PassageLookup::goLive(int slide)
{
    if (!shown() || !m_live || slide < 0)
        return false;
    QString refusal;
    const LiveItem live = render(m_item, &refusal);
    return refusal.isEmpty() && slide < live.slides.size() && m_live->show(live, slide);
}

bool PassageLookup::addToService()
{
    return shown() && m_services->addScripture(m_services->openId(), m_item.body);
}

QVariantList PassageLookup::history() const
{
    return QSettings().value(kHistoryKey).toList();
}

bool PassageLookup::shown() const
{
    return m_services && m_services->showSource() == ServiceList::ShowSource::Passage && !m_item.id.isNull();
}

QString PassageLookup::title() const
{
    return shown() ? m_item.title : QString();
}

QVariantList PassageLookup::slides() const
{
    return shown() ? slideMaps(render(m_item).slides, /*songGroups=*/false) : QVariantList();
}

QString PassageLookup::itemId() const
{
    return shown() ? m_item.id.toString(QUuid::WithoutBraces) : QString();
}

void PassageLookup::remember(const QString &reference, const QString &query)
{
    QVariantList entries = history();
    entries.removeIf([&](const QVariant &e) { return e.toMap().value("reference").toString() == reference; });
    entries.prepend(QVariantMap{{"reference", reference}, {"query", query}});
    QSettings().setValue(kHistoryKey, entries.mid(0, kMaxHistory));
    emit historyChanged();
}

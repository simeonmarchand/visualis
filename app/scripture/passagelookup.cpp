#include "scripture/passagelookup.h"

#include "library/servicelist.h"
#include "live/livestate.h"
#include "scripture/biblelibrary.h"
#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "scripture/reference.h"
#include "scripture/translationstore.h"

#include <QQmlEngine>
#include <QSettings>

#include <algorithm>

using namespace visualis;

namespace {

const QString kHistoryKey = QStringLiteral("scripture/lookupHistory");

// The translation a looked-up passage names, or empty when it follows the church's default.
QString pickedTranslation(const ServiceItem &item)
{
    return itempassage::translations(item.passage).value(0);
}

// Whether two history entries are the same passage in the same translation.
bool sameEntry(const QVariantMap &a, const QVariantMap &b)
{
    return a.value("reference") == b.value("reference")
           && a.value("translation").toString().compare(b.value("translation").toString(), Qt::CaseInsensitive) == 0;
}

} // namespace

PassageLookup::PassageLookup(ServiceList *services, LiveState *live, BibleLibrary *bibles, QObject *parent)
    : QObject(parent), m_services(services), m_live(live), m_bibles(bibles), m_default(defaultTranslation())
{
    // Only when the passage comes or goes: every service rebuild announces a selection, and
    // a grid read again starts from the top.
    if (services)
        connect(services, &ServiceList::selectionChanged, this, [this] {
            if (shown() != m_wasShown) {
                m_wasShown = shown();
                emit changed();
            }
        });
    if (bibles)   // the previews; what's on screen stays, as a live reading does
        connect(bibles, &BibleLibrary::changed, this, [this] {
            if (!isLive())   // the live passage's slides don't depend on the Bibles
                emit changed();
            // An entry saved without a translation means the default.
            if (const QString now = defaultTranslation(); now != m_default) {
                m_default = now;
                emit historyChanged();
            }
        });
    // The passage coming onto or leaving the screen changes which slides are listed, and a
    // warning about it no longer applies once it has left.
    if (live) {
        // The banner has LiveState's reason now, and a warning isn't ours to clear over it.
        connect(live, &LiveState::refused, this, [this] { m_warned = false; });
        connect(live, &LiveState::changed, this, [this] {
            const bool onScreen = isLive();
            if (onScreen == m_wasLive)
                return;
            m_wasLive = onScreen;
            if (!onScreen && m_warned) {
                m_warned = false;
                emit reported(QString());
            }
            if (shown())
                emit changed();
        });
    }
}

PassageLookup *PassageLookup::create(QQmlEngine *qml, QJSEngine *)
{
    return new PassageLookup(qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                             qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                             qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary"));
}

bool PassageLookup::show(const QString &reference, const QString &translation)
{
    if (!m_services || !m_live)
        return false;
    const ReadReference read = readReference(reference);
    if (!read.ok())
        return refuse(read.error);
    ServiceItem item = m_services->newReading(read, translation);
    item.id = QUuid::createUuid();
    const QString picked = pickedTranslation(item);
    if (!picked.isEmpty() && m_bibles) {
        if (const QString why = m_bibles->whyNotShown(picked, read.ranges); !why.isEmpty())
            return refuse(why);
    }
    QString refusal;
    const LiveItem live = render(item, &refusal);
    if (!refusal.isEmpty())
        return refuse(refusal);
    if (!m_live->show(live))   // LiveState says why itself (refused)
        return false;
    // A reading in a service keeps these on its item. A looked-up passage has no item.
    m_item = item;
    m_wasLive = true;
    report(live.warnings);
    remember(item.title, item.body, picked.isEmpty() ? defaultTranslation() : picked);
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
    if (refusal.isEmpty() && slide >= live.slides.size())
        refusal = tr("%1 has no slide %2.").arg(m_item.title).arg(slide + 1);
    if (!refusal.isEmpty())
        return refuse(refusal);
    if (!m_live->show(live, slide))   // LiveState says why itself (refused)
        return false;
    m_wasLive = true;
    report(live.warnings);
    return true;
}

bool PassageLookup::listLive()
{
    if (!m_live || !m_services || !m_live->fromNoService())
        return false;
    m_item = *m_live->item().source;   // after a crash, the one recovered
    m_wasLive = true;
    m_services->showPassage();
    emit changed();
    return true;
}

bool PassageLookup::addToService()
{
    return shown() && m_services->addScripture(m_services->openId(), m_item.body, -1, pickedTranslation(m_item));
}

QVariantList PassageLookup::history() const
{
    // Another version or a hand edit may have left entries that aren't a reference and a query.
    QVariantList kept;
    for (const QVariant &entry : QSettings().value(kHistoryKey).toList()) {
        const QVariantMap e = entry.toMap();
        const QString translation = e.value("translation").toString();   // none before #637
        const QVariantMap read{{"reference", e.value("reference").toString()}, {"query", e.value("query").toString()},
                               {"translation", translation.isEmpty() ? defaultTranslation() : translation}};
        // An entry without a translation can become the same as another when the default changes.
        const bool listed = std::any_of(kept.cbegin(), kept.cend(), [&](const QVariant &k) { return sameEntry(k.toMap(), read); });
        if (!read.value("reference").toString().isEmpty() && !read.value("query").toString().isEmpty() && !listed)
            kept << read;
        if (kept.size() == kMaxHistory)
            break;
    }
    return kept;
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
    if (!shown())
        return {};
    // On screen, the slides are the live item's, as a service reading's grid shows its live
    // copy: a tile then sends the verse it shows, whatever the Bibles say now.
    return slideMaps(isLive() ? m_live->item().slides : render(m_item).slides, /*songGroups=*/false);
}

bool PassageLookup::refuse(const QString &why)
{
    m_warned = false;   // a refusal is about an action: it stays up, and replaces a warning
    emit reported(tr("Nothing was shown: %1").arg(why));
    return false;
}

void PassageLookup::report(const QStringList &warnings)
{
    m_warned = !warnings.isEmpty();
    emit reported(warnings.join(QLatin1Char(' ')));
}

bool PassageLookup::isLive() const
{
    return m_live && !m_item.id.isNull() && m_live->itemId() == m_item.id;
}

QString PassageLookup::itemId() const
{
    return shown() ? m_item.id.toString(QUuid::WithoutBraces) : QString();
}

QString PassageLookup::defaultTranslation() const
{
    return m_bibles ? m_bibles->defaultTranslation() : QString::fromLatin1(TranslationStore::kDefaultTranslation);
}

void PassageLookup::remember(const QString &reference, const QString &query, const QString &translation)
{
    QVariantList entries = history();
    const QVariantMap entry{{"reference", reference}, {"query", query}, {"translation", translation}};
    entries.removeIf([&](const QVariant &e) { return sameEntry(e.toMap(), entry); });
    entries.prepend(entry);
    QSettings().setValue(kHistoryKey, entries.mid(0, kMaxHistory));
    emit historyChanged();
}

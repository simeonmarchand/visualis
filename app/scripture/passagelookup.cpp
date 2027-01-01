#include "scripture/passagelookup.h"

#include "library/servicelist.h"
#include "live/livestate.h"
#include "scripture/biblelibrary.h"
#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "scripture/reference.h"

#include <QQmlEngine>
#include <QSettings>

#include <algorithm>

using namespace visualis;

namespace {

const QString kHistoryKey = QStringLiteral("scripture/lookupHistory");

// The translation stored with a looked-up passage, or empty when the passage uses the church's default.
QString pickedTranslation(const ServiceItem &item)
{
    return itempassage::translations(item.passage).value(0);
}

// A saved entry with the translation to look it up in. That is its own, or the default for an entry from before #637.
QVariantMap inItsTranslation(QVariantMap entry, const QString &churchDefault)
{
    if (entry.value("translation").toString().isEmpty())
        entry["translation"] = churchDefault;
    return entry;
}

// Whether `expansion` shows the passage's words in `translation`. It may show the fallback instead, or only the
// number of a verse that `translation` leaves out.
bool showsIn(const ScriptureExpansion &expansion, const QString &translation)
{
    return expansion.translations.value(0).compare(translation, Qt::CaseInsensitive) == 0
           && std::any_of(expansion.verses.cbegin(), expansion.verses.cend(), [](const ReadingVerse &v) { return !v.text.isEmpty(); });
}

// Whether two history entries are the same passage in the same translation.
bool sameEntry(const QVariantMap &a, const QVariantMap &b)
{
    return a.value("reference") == b.value("reference")
           && a.value("translation").toString().compare(b.value("translation").toString(), Qt::CaseInsensitive) == 0;
}

// The saved entries, at most kMaxHistory. Another version or a hand edit may have left entries that aren't a
// reference and a query. Entries from before #637 have no translation.
QList<QVariantMap> storedHistory()
{
    QList<QVariantMap> kept;
    for (const QVariant &entry : QSettings().value(kHistoryKey).toList()) {
        const QVariantMap e = entry.toMap();
        const QVariantMap read{{"reference", e.value("reference").toString()}, {"query", e.value("query").toString()},
                               {"translation", e.value("translation").toString()}};
        if (!read.value("reference").toString().isEmpty() && !read.value("query").toString().isEmpty())
            kept << read;
        if (kept.size() == PassageLookup::kMaxHistory)
            break;
    }
    return kept;
}

} // namespace

PassageLookup::PassageLookup(ServiceList *services, LiveState *live, BibleLibrary *bibles, QObject *parent)
    : QObject(parent), m_services(services), m_live(live), m_bibles(bibles), m_default(BibleLibrary::defaultOf(bibles))
{
    // Only when the passage comes or goes: every service rebuild announces a selection, and
    // a grid read again starts from the top.
    if (services)
        connect(services, &ServiceList::selectionChanged, this, [this] {
            if (shown() != m_wasShown) {
                m_wasShown = shown();
                announce();
            }
        });
    if (bibles)   // the previews; what's on screen stays, as a live reading does
        connect(bibles, &BibleLibrary::changed, this, [this] {
            // API.Bible's chapters arrive one by one (#208), and most of them are for another reading.
            if (listedSlides() != m_announced)
                announce();
            // An entry saved without a translation uses the default.
            if (const QString now = m_bibles->defaultTranslation(); now != m_default) {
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
                announce();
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
    // The operator saw this translation's name, and its text may arrive soon, so the fallback isn't shown (#208).
    if (m_bibles && findApiText(m_bibles->texts().api, translation))
        if (const QString why = m_bibles->whyNotShown(translation, read.ranges); !why.isEmpty())
            return refuse(why);
    ServiceItem item = newReading(read, translation, BibleLibrary::defaultOf(m_bibles));
    item.id = QUuid::createUuid();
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
    const QString picked = pickedTranslation(item);
    remember(item.title, item.body, picked.isEmpty() ? BibleLibrary::defaultOf(m_bibles) : picked);
    m_services->showPassage();
    announce();
    return true;
}

LiveItem PassageLookup::render(const ServiceItem &item, QString *refusal) const
{
    const RenderedItem reading = m_services->expandReading(item);
    const LiveItem &live = reading.live;
    if (!refusal)
        return live;
    if (const QString picked = pickedTranslation(item); !picked.isEmpty() && !showsIn(reading.expansion, picked))
        *refusal = whyNotIn(picked, item);
    else if (!live.error.isEmpty())
        *refusal = live.error;
    else if (live.slides.isEmpty())   // live with no slide, the screen would go blank
        *refusal = live.warnings.isEmpty() ? tr("%1 has no text to show.").arg(item.title)
                                           : live.warnings.join(QLatin1Char(' '));
    return live;
}

QString PassageLookup::whyNotIn(const QString &translation, const ServiceItem &item) const
{
    const QString why = m_bibles ? m_bibles->whyNotShown(translation, parseReference(item.body).ranges) : QString();
    // There is no known reason why it can't show the passage. This happens while another program has the library or
    // its text locked.
    return why.isEmpty() ? tr("%1 can't show %2 right now. Try again in a moment.").arg(translation, item.title) : why;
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
    announce();
    return true;
}

bool PassageLookup::addToService()
{
    return shown() && m_services->addScripture(m_services->openId(), m_item.body, -1, pickedTranslation(m_item));
}

QVariantList PassageLookup::history() const
{
    QVariantList listed;
    for (const QVariantMap &stored : storedHistory()) {
        const QVariantMap entry = inItsTranslation(stored, BibleLibrary::defaultOf(m_bibles));
        // When the default changes, an entry without a translation can become the same as another entry.
        if (std::none_of(listed.cbegin(), listed.cend(), [&](const QVariant &l) { return sameEntry(l.toMap(), entry); }))
            listed << entry;
    }
    return listed;
}

QList<PassageLookup::Saved> PassageLookup::saved()
{
    QList<Saved> out;
    for (const QVariantMap &entry : storedHistory())
        out << Saved{entry.value("query").toString(), entry.value("translation").toString()};
    return out;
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
    return slideMaps(listedSlides(), /*songGroups=*/false);
}

QList<LiveSlide> PassageLookup::listedSlides() const
{
    if (!shown())
        return {};
    return isLive() ? m_live->item().slides : render(m_item).slides;
}

void PassageLookup::announce()
{
    m_announced = listedSlides();
    emit changed();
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

void PassageLookup::remember(const QString &reference, const QString &query, const QString &translation)
{
    const QVariantMap entry{{"reference", reference}, {"query", query}, {"translation", translation}};
    QVariantList entries{entry};
    for (const QVariantMap &stored : storedHistory()) {
        if (!sameEntry(inItsTranslation(stored, BibleLibrary::defaultOf(m_bibles)), entry))
            entries << stored;   // as it was saved, so that one without a translation goes on following the default
    }
    QSettings().setValue(kHistoryKey, entries.mid(0, kMaxHistory));
    emit historyChanged();
}

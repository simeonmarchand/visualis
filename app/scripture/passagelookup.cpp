#include "scripture/passagelookup.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"

#include <QQmlEngine>
#include <QSettings>

using namespace visualis;

namespace {

const QString kHistoryKey = QStringLiteral("scripture/lookupHistory");

} // namespace

PassageLookup::PassageLookup(ServiceList *services, LiveState *live, SongLibrary *songs, QObject *parent)
    : QObject(parent), m_services(services), m_live(live)
{
    // Picking a service item or a library song is what Show mode lists from then on.
    if (services)
        connect(services, &ServiceList::selectionChanged, this, [this] {
            if (!m_services->showsLibrarySong())
                hide();
        });
    if (songs)
        connect(songs, &SongLibrary::selectionChanged, this, [this, songs] {
            if (!songs->selectedId().isEmpty())
                hide();
        });
}

PassageLookup *PassageLookup::create(QQmlEngine *qml, QJSEngine *)
{
    return new PassageLookup(qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                             qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                             qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

bool PassageLookup::show(const QString &reference, int slide)
{
    if (!m_services || !m_live)
        return false;
    const std::optional<ServiceList::Reading> reading = m_services->lookUp(reference);
    if (!reading)
        return false;
    remember(reading->item.title, reading->item.body);
    const bool shownAtSlide = m_live->show(reading->live, slide);
    m_shown = reading->live;
    m_services->showLibrarySong();
    emit shownChanged();
    return shownAtSlide;
}

bool PassageLookup::goLive(int slide)
{
    if (!m_shown || !m_live || slide < 0 || slide >= m_shown->slides.size())
        return false;
    return m_live->show(*m_shown, slide);
}

bool PassageLookup::addToService()
{
    return m_shown && m_services && m_services->addScripture(m_services->openId(), m_shown->source->body);
}

QString PassageLookup::title() const
{
    return m_shown ? m_shown->source->title : QString();
}

QVariantList PassageLookup::slides() const
{
    return m_shown ? slideMaps(m_shown->slides, /*songGroups=*/false) : QVariantList();
}

QString PassageLookup::itemId() const
{
    return m_shown ? m_shown->id().toString(QUuid::WithoutBraces) : QString();
}

void PassageLookup::hide()
{
    if (!m_shown)
        return;
    m_shown.reset();
    emit shownChanged();
}

QVariantList PassageLookup::history() const
{
    return QSettings().value(kHistoryKey).toList();
}

void PassageLookup::remember(const QString &reference, const QString &query)
{
    QVariantList entries = history();
    entries.removeIf([&](const QVariant &e) { return e.toMap().value("reference").toString() == reference; });
    entries.prepend(QVariantMap{{"reference", reference}, {"query", query}});
    QSettings().setValue(kHistoryKey, entries.mid(0, kMaxHistory));
    emit historyChanged();
}

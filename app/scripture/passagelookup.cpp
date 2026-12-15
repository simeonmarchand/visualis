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
    : QObject(parent), m_services(services), m_live(live), m_songs(songs)
{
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
    return m_live->show(reading->live, slide);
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

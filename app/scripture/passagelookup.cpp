#include "scripture/passagelookup.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"

#include <QQmlEngine>

using namespace visualis;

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
    return reading && m_live->show(reading->live, slide);
}

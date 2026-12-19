#include "library/presentationlibrary.h"

#include "library/library.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"

#include <QDir>
#include <QQmlEngine>
#include <QUrl>

#include <algorithm>

using namespace visualis;

namespace {
QString whyNotDeleted(const PresentationStore::Result &r)
{
    return r.busy ? PresentationLibrary::tr("another program is using the library. Try again.") : r.error;
}
} // namespace

PresentationLibrary::PresentationLibrary(SongLibrary *songs, ServiceList *services, LiveState *live, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_services(services)
    , m_live(live)
{
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &PresentationLibrary::reload);
    // An item added or removed changes which services show a presentation, and adding a deck
    // adds one.
    if (m_services) {
        connect(m_services, &ServiceList::servicesChanged, this, &PresentationLibrary::reload);
        connect(m_services, &ServiceList::serviceChanged, this, &PresentationLibrary::reload);
    }
    reload();
}

PresentationLibrary *PresentationLibrary::create(QQmlEngine *qml, QJSEngine *)
{
    return new PresentationLibrary(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                                   qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                                   qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
}

void PresentationLibrary::reload()
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    QList<PresentationStore::Summary> fresh = library ? PresentationStore(*library).list() : QList<PresentationStore::Summary>{};
    // serviceChanged comes with every edit; rebuilding the tiles each time would end a drag.
    if (fresh == m_list)
        return;
    m_list = std::move(fresh);
    emit presentationsChanged();
}

void PresentationLibrary::setSearch(const QString &search)
{
    if (search == m_search)
        return;
    m_search = search;
    emit presentationsChanged();
}

QVariantList PresentationLibrary::presentations() const
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    const QDir media(library ? library->mediaPath() : QString());
    QVariantList out;
    for (const PresentationStore::Summary &p : m_list) {
        if (!SongLibrary::matches(p.title, m_search))
            continue;
        const QString slides = p.slideCount == 1 ? tr("1 slide") : tr("%1 slides").arg(p.slideCount);
        const QString services = p.services == 0   ? tr("in no service")
                                 : p.services == 1 ? tr("in 1 service")
                                                   : tr("in %1 services").arg(p.services);
        out << QVariantMap{
            {"id", p.id.toString(QUuid::WithoutBraces)},
            {"title", p.title},
            {"thumbnail", p.firstSlideFile.isEmpty() ? QUrl() : QUrl::fromLocalFile(media.filePath(p.firstSlideFile))},
            {"details", tr("%1, %2").arg(slides, services)},
            {"services", p.services},
        };
    }
    return out;
}

int PresentationLibrary::unusedCount() const
{
    return int(std::ranges::count_if(m_list, [](const PresentationStore::Summary &p) { return p.services == 0; }));
}

QStringList PresentationLibrary::usedBy(const QString &id) const
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    return library ? PresentationStore(*library).usedBy(QUuid::fromString(id)) : QStringList{};
}

bool PresentationLibrary::remove(const QString &id)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    const QUuid uuid = QUuid::fromString(id);
    const auto listed = std::ranges::find(m_list, uuid, &PresentationStore::Summary::id);
    if (!library || listed == m_list.cend())
        return false;
    if (const QString why = whyInUse(uuid); !why.isEmpty()) {
        setReport(tr("Couldn't delete \"%1\": %2").arg(listed->title, why));
        return false;
    }
    if (const PresentationStore::Result r = PresentationStore(*library).remove({uuid}); !r.ok) {
        setReport(tr("Couldn't delete \"%1\": %2").arg(listed->title, whyNotDeleted(r)));
        return false;
    }
    reload();
    if (m_services)
        m_services->presentationsDeleted();
    return true;
}

bool PresentationLibrary::removeUnused()
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return false;
    reload();   // a deck saved into a service that isn't open signals nothing
    QList<QUuid> unused;
    QStringList live;
    for (const PresentationStore::Summary &p : std::as_const(m_list)) {
        if (p.services > 0)
            continue;
        if (whyInUse(p.id).isEmpty())
            unused << p.id;
        else
            live << p.title;
    }
    QStringList report;
    if (!unused.isEmpty()) {
        if (const PresentationStore::Result r = PresentationStore(*library).remove(unused); !r.ok) {
            setReport(tr("Couldn't delete the unused presentations: %1").arg(whyNotDeleted(r)));
            return false;
        }
        report << (unused.size() == 1 ? tr("Deleted 1 unused presentation.")
                                      : tr("Deleted %1 unused presentations.").arg(unused.size()));
    }
    for (const QString &title : std::as_const(live))
        report << tr("\"%1\" is live, so it wasn't deleted.").arg(title);
    if (report.isEmpty())
        report << tr("Every presentation is in a service.");
    setReport(report.join(' '));
    if (unused.isEmpty())
        return false;
    reload();   // no item shows them, so the services stay as they are
    return true;
}

QString PresentationLibrary::whyInUse(const QUuid &id) const
{
    const LiveItem *live = m_live ? &m_live->item() : nullptr;
    if (live && live->source && live->source->kind == ServiceItem::Kind::Presentation && live->source->ref == id)
        return tr("it's live. Show something else before deleting it.");
    return {};
}

void PresentationLibrary::setReport(const QString &report)
{
    m_report = report;
    emit reportChanged();
}

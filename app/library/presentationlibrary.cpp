#include "library/presentationlibrary.h"

#include "library/library.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"

#include <QDir>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QUrl>

#include <algorithm>

using namespace visualis;

Q_STATIC_LOGGING_CATEGORY(lcPresentations, "visualis.presentations")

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
    if (m_songs) {
        connect(m_songs, &SongLibrary::libraryChanged, this, &PresentationLibrary::reload);
        connect(m_songs, &SongLibrary::itemsImported, this, &PresentationLibrary::reload);
    }
    // Adding or removing an item changes which services show a presentation. Adding a deck,
    // in the open service or another, adds a presentation.
    if (m_services) {
        connect(m_services, &ServiceList::servicesChanged, this, &PresentationLibrary::reload);
        connect(m_services, &ServiceList::serviceChanged, this, &PresentationLibrary::reload);
        connect(m_services, &ServiceList::storedServiceChanged, this, &PresentationLibrary::reload);
    }
    reload();
}

PresentationLibrary *PresentationLibrary::create(QQmlEngine *qml, QJSEngine *)
{
    return new PresentationLibrary(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                                   qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                                   qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
}

Library *PresentationLibrary::library() const
{
    return m_songs ? m_songs->library() : nullptr;
}

void PresentationLibrary::reload()
{
    Library *library = this->library();
    QList<PresentationStore::Summary> fresh = library ? PresentationStore(*library).list() : QList<PresentationStore::Summary>{};
    // serviceChanged fires on every edit. Rebuilding the tiles each time would end a drag.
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

QVariant PresentationLibrary::usedBy(const QString &id) const
{
    Library *library = this->library();
    if (!library)
        return {};
    const std::optional<QStringList> titles = PresentationStore(*library).usedBy(QUuid::fromString(id));
    return titles ? QVariant(*titles) : QVariant();
}

bool PresentationLibrary::remove(const QString &id)
{
    Library *library = this->library();
    if (!library)
        return false;
    setReport(QString());   // an earlier failure's report would outlive the deck it named
    const QUuid uuid = QUuid::fromString(id);
    const QString gone = tr("Nothing was deleted: that presentation is no longer in the library.");
    const auto listed = std::ranges::find(m_list, uuid, &PresentationStore::Summary::id);
    if (listed == m_list.cend()) {
        setReport(gone);
        return false;
    }
    // The live presentation's slide files are on screen.
    if (!uuid.isNull() && uuid == livePresentation()) {
        setReport(tr("Couldn't delete \"%1\": it's live. Show something else before deleting it.").arg(listed->title));
        return false;
    }
    const PresentationStore::Result r = PresentationStore(*library).remove({uuid});
    if (!r.ok) {
        setReport(tr("Couldn't delete \"%1\": %2").arg(listed->title, whyNotDeleted(r)));
        return false;
    }
    if (r.removed == 0) {   // another program deleted it first
        setReport(gone);
        reload();
        return false;
    }
    deleted();
    return true;
}

bool PresentationLibrary::removeUnused()
{
    Library *library = this->library();
    if (!library)
        return false;
    const QUuid live = livePresentation();
    const auto liveRow = std::ranges::find(m_list, live, &PresentationStore::Summary::id);
    const PresentationStore::Result r = PresentationStore(*library).removeUnused(live);
    if (!r.ok) {
        setReport(tr("Couldn't delete the unused presentations: %1").arg(whyNotDeleted(r)));
        return false;
    }
    QStringList report;
    if (r.removed > 0)
        report << (r.removed == 1 ? tr("Deleted 1 unused presentation.")
                                  : tr("Deleted %1 unused presentations.").arg(r.removed));
    if (!live.isNull() && liveRow != m_list.cend() && liveRow->services == 0)
        report << tr("\"%1\" is live, so it wasn't deleted.").arg(liveRow->title);
    if (report.isEmpty())
        report << tr("Every presentation is in a service.");
    setReport(report.join(' '));
    if (r.removed == 0)
        return false;
    deleted();
    return true;
}

void PresentationLibrary::deleted()
{
    reload();
    if (m_services)
        m_services->presentationsDeleted();
}

QUuid PresentationLibrary::livePresentation() const
{
    const LiveItem *live = m_live ? &m_live->item() : nullptr;
    if (live && live->source && live->source->kind == ServiceItem::Kind::Presentation)
        return live->source->ref;
    return {};
}

void PresentationLibrary::setReport(const QString &report)
{
    m_report = report;
    if (!report.isEmpty())
        qCInfo(lcPresentations).noquote() << report;
    emit reportChanged();
}

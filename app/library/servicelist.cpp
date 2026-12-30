#include "library/servicelist.h"

#include "library/cclilicense.h"
#include "library/deckwatch.h"
#include "library/hexcolor.h"
#include "library/library.h"
#include "library/medialibrary.h"
#include "library/mediapreflight.h"
#include "library/missingmediasearch.h"
#include "library/servicemediacheck.h"
#include "library/songlibrary.h"
#include "live/airguard.h"
#include "live/itemtiming.h"
#include "live/liveitem.h"
#include "live/livemark.h"
#include "live/livestate.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "output/regionlayout.h"
#include "pco/itemlink.h"
#include "pco/itemmedia.h"
#include "pco/songlink.h"
#include "presentation/presentationsong.h"
#include "presentation/presentationstore.h"
#include "scripture/biblelibrary.h"
#include "scripture/itempassage.h"
#include "scripture/reference.h"
#include "scripture/scriptureexpander.h"
#include "scripture/translationstore.h"
#include "service/servicejson.h"
#include "service/servicestore.h"
#include "service/servicetotals.h"
#include "song/slidelist.h"
#include "song/songmatch.h"
#include "song/songstore.h"
#include "template/overrides.h"

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace visualis;

Q_LOGGING_CATEGORY(lcServices, "visualis.services")

namespace {
QString braceless(const QUuid &id) { return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces); }
constexpr auto kLastServiceSetting = "operator.lastService";
constexpr auto kServiceSuffix = ".visualis-service.json";

// The details for a report line are the line followed by `more`. Returns no details when
// `more` is empty.
QString detailsFor(const QString &line, const QString &more)
{
    return more.isEmpty() ? QString() : line + QStringLiteral("\n\n") + more;
}

qsizetype findItem(const QList<ServiceItem> &items, const QUuid &id)
{
    if (id.isNull())
        return -1;
    for (qsizetype i = 0; i < items.size(); ++i) {
        if (items[i].id == id)
            return i;
    }
    return -1;
}

bool canHaveBackground(const ServiceItem &item)
{
    return item.kind == ServiceItem::Kind::Song || item.kind == ServiceItem::Kind::Text;
}

// Names any slide in its item, for ServiceList::setSlideTime and setSlideMacro.
QString itemSlideKey(const LiveSlide &s)
{
    return slideKey(s.slide.groupId, s.slide.indexInGroup);
}

// Whether a slide in the item's list has its own time (#602).
bool hasOwnTimes(const LiveItem &item)
{
    return item.source && std::ranges::any_of(shownSlides(item), [&](const LiveSlide &s) {
        return overrides::ownSlideSeconds(item.source->overrides, itemSlideKey(s)).has_value();
    });
}

QString cantTakeMedia(const ServiceItem &item)
{
    return ServiceList::tr("Nothing was changed: \"%1\" can't show a file.").arg(item.title);
}

bool matchesBrokenOwnMedia(const ServiceItem &item, const ItemPreflight &problem)
{
    if (!problem.canRelink || problem.brokenAsset.isNull())
        return false;
    switch (problem.brokenTarget) {
    case ItemPreflight::OwnMedia::Media:
        return item.kind == ServiceItem::Kind::Media && item.ref == problem.brokenAsset;
    case ItemPreflight::OwnMedia::Background:
        return canHaveBackground(item) && overrideBackground(item.overrides).mediaAsset() == problem.brokenAsset;
    case ItemPreflight::OwnMedia::None:
        return false;
    }
    return false;
}

// Insertion index in `items`: beside `anchor` when it is still present, else `fallback` clamped.
qsizetype insertionIndex(const QList<ServiceItem> &items, const QUuid &anchor, bool afterAnchor, qsizetype fallback)
{
    if (const qsizetype i = findItem(items, anchor); i >= 0)
        return afterAnchor ? i + 1 : i;
    return std::min(fallback, items.size());
}

bool onlyRunSettingsDiffer(ServiceItem before, const ServiceItem &after)
{
    overrides::takeRunSettings(before.overrides, after.overrides);
    return before == after;
}

// Puts `keep`, when given, in place of the item with its id.
void keepIn(QList<LiveItem> &items, const LiveItem *keep)
{
    for (LiveItem &item : items) {
        if (keep && keep->source && item.id() == keep->id())
            item = *keep;
    }
}

QList<QUuid> missingAssets(const MediaChecks &checks)
{
    QList<QUuid> out;
    for (auto it = checks.cbegin(); it != checks.cend(); ++it) {
        if (it->status == MediaStatus::Missing)
            out << it.key();
    }
    return out;
}

QString busyReport(const QString &what)
{
    return ServiceList::tr("%1: the library is in use by another program. Try again.").arg(what);
}
bool isMediaSlide(const LiveSlide &slide)
{
    return !slide.content && !slide.lowerThird;
}

// The background the slide's tile draws, or null for none. A tile leaves out one that a text slide
// inherits (#513).
BackgroundRef tileBackground(const LiveSlide &slide)
{
    return slide.background && (isMediaSlide(slide) || slide.background->own()) ? slide.background->background
                                                                              : BackgroundRef();
}

} // namespace

ServiceList::ServiceList(SongLibrary *songs, LiveState *live, MediaLibrary *media, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_lastService(kLastServiceSetting, tr("The service that was open last time"),
                    [this] { return m_songs ? m_songs->library() : nullptr; }, [this](const SavedText::Change &change) {
                        if (change.late && !wentElsewhere())
                            openService(m_lastService.value());
                    })
    , m_live(live)
    , m_mediaLibrary(media)
{
    m_decks = new DeckWatch(this);
    connect(m_decks, &DeckWatch::changed, this, &ServiceList::serviceChanged);
    if (media) {
        QPointer<MediaLibrary> library = media;
        const auto snapshot = [library] { return library ? library->snapshot() : MediaSnapshot{}; };
        m_preflight = new MediaPreflight(snapshot, this);
        connect(m_preflight, &MediaPreflight::changed, this, [this] {
            if (updateItemProblems())
                emit serviceChanged();
            m_announcedPreflight = preflightReport();
            emit preflightChanged();
            if (m_preflight->checking())
                return;
            if (!m_reportedCheck.isNull()) {
                if (isOpenService(m_reportedCheck)) {
                    const QUuid checked = std::exchange(m_reportedCheck, QUuid());
                    if (reportFromJob(ServiceMediaCheck::resultLine(m_open->title, m_announcedPreflight.text())))
                        m_shownCheck = checked;
                } else {
                    dropReportedCheck();   // the service closed before the check ended: nothing to say
                }
            }
            updateCheckLine();
            // When the search ends, its report line replaces the check's line. The search's
            // line says what happened to the missing files. The banner still counts the files
            // that remain missing after the check reruns.
            if (m_missingSearch)
                m_missingSearch->searchFor(missingAssets(m_preflight->checks()));
        });
        m_otherCheck = new ServiceMediaCheck(snapshot, this);
        connect(m_otherCheck, &ServiceMediaCheck::started, this,
                [this](const QString &line) {
                    setReport(line, {}, /*inProgress=*/true);
                    m_reportIsFromJob = true;
                });
        connect(m_otherCheck, &ServiceMediaCheck::reported, this, [this](const QString &line) { reportFromJob(line); });
        connect(m_otherCheck, &ServiceMediaCheck::cancelled, this, &ServiceList::dropProgressReport);
        // The checks report the files they find in iCloud to the media library, so the tiles show them too. The
        // open service's check also updates when the media download reports a change (#631).
        connect(m_preflight, &MediaPreflight::foundInCloud, media, &MediaLibrary::noteInCloud);
        connect(m_otherCheck, &ServiceMediaCheck::foundInCloud, media, &MediaLibrary::noteInCloud);
        connect(media, &MediaLibrary::inCloudChanged, m_preflight, &MediaPreflight::downloadsChanged);
        // An asset imported or deleted may be one the service shows. An import says so about
        // every 100 ms, so wait for it to go quiet rather than start over each time.
        m_recheck = new QTimer(this);
        m_recheck->setSingleShot(true);
        m_recheck->setInterval(500);
        connect(m_recheck, &QTimer::timeout, this, [this] {
            if (m_open)
                startPreflight();
        });
        m_media = media->snapshot();
        connect(media, &MediaLibrary::snapshotChanged, this, [this, media] {
            const MediaSnapshot before = std::exchange(m_media, media->snapshot());
            m_drawnAssets.clear();
            if (!m_open)
                return;
            // During an import the media library reports a change every 100 ms, so the rows
            // rebuild only when a length changed, or the scaling of a file their tiles draw (#420).
            const auto lengthChanged = [&](const ServiceItem &it) {
                return runningTime(it, before) != runningTime(it, m_media);
            };
            QSet<QUuid> rescaled;
            for (const MediaAsset &asset : std::as_const(m_media.assets)) {
                const auto old = before.assets.constFind(asset.id);
                if (old != before.assets.constEnd() && old->scaling != asset.scaling)
                    rescaled << asset.id;
            }
            const auto drawsRescaled = [&](const LiveItem &item) {
                return std::ranges::any_of(shownSlides(item), [&](const LiveSlide &slide) {
                    return rescaled.contains(tileBackground(slide).mediaAsset());
                });
            };
            if (std::ranges::any_of(m_open->items, lengthChanged)
                || (!rescaled.isEmpty() && std::ranges::any_of(m_liveItems, drawsRescaled)))
                emit serviceChanged();
            const bool pending = m_recheck->isActive();
            m_recheck->start();
            if (!pending)
                emit preflightChanged();   // a check is on its way
        });
    }
    if (m_songs) {
        connect(m_songs, &SongLibrary::libraryClosing, this, &ServiceList::closeStore);
        connect(m_songs, &SongLibrary::libraryChanged, this, &ServiceList::libraryChanged);
        connect(m_songs, &SongLibrary::itemsImported, this, &ServiceList::servicesChanged);
        connect(m_songs, &SongLibrary::templatesChanged, this, [this] { refresh(true); });
        connect(m_songs->ccliLicenseSetting(), &CcliLicense::numberChanged, this, &ServiceList::licenseChanged);
        // A song edited or deleted changes the items that use it; the song list's filter doesn't.
        connect(m_songs, &SongLibrary::storedSongsChanged, this, &ServiceList::refreshShownServices);
        // A style edit or a background set on a slide itself (#513) changes only the items that use its song.
        connect(m_songs, &SongLibrary::slideOverridesSaved, this, [this](const QList<Song> &songs) {
            const auto hasOne = [&songs](const QList<LiveItem> &items) {
                return std::any_of(items.cbegin(), items.cend(), [&songs](const LiveItem &item) {
                    return item.source && item.source->kind == ServiceItem::Kind::Song
                        && std::any_of(songs.cbegin(), songs.cend(), [&item](const Song &song) { return item.source->ref == song.id; });
                });
            };
            if (hasOne(m_liveItems) || (m_live && hasOne(m_live->serviceItems())))
                refresh(true);
        });
    }
    if (m_live)
        connect(m_live, &LiveState::changed, this, &ServiceList::followLive);
    libraryChanged();
}

ServiceList::~ServiceList() = default;

ServiceList *ServiceList::create(QQmlEngine *qml, QJSEngine *)
{
    // MediaLibrary and BibleLibrary come first, so they follow a library change before the service reopens.
    auto *media = qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
    auto *bibles = qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
    auto *list = new ServiceList(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                                 qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"), media);
    list->followBibles(bibles);
    list->followMissingSearch(qml->singletonInstance<MissingMediaSearch *>("Visualis.Ui", "MissingMediaSearch"));
    return list;
}

void ServiceList::followMissingSearch(MissingMediaSearch *search)
{
    if (m_missingSearch)
        disconnect(m_missingSearch, nullptr, this, nullptr);
    m_missingSearch = search;
    if (search)
        connect(search, &MissingMediaSearch::finished, this, [this, search] { reportFromJob(search->report(), search->details()); });
}

void ServiceList::followBibles(BibleLibrary *bibles)
{
    disconnect(m_biblesChanged);
    m_bibles = bibles;
    m_scripture = bibles ? std::make_unique<ScriptureExpander>(bibles->texts()) : nullptr;
    if (bibles)
        m_biblesChanged = connect(bibles, &BibleLibrary::changed, this, &ServiceList::biblesChanged);
    biblesChanged();
}

void ServiceList::biblesChanged()
{
    if (m_bibles && m_scripture && m_scripture->texts() != m_bibles->texts())
        m_scripture->setTexts(m_bibles->texts());   // a translation installed, removed or read late
    renderAroundLive();
}

void ServiceList::setAudienceAspect(qreal aspect)
{
    if (!std::isfinite(aspect) || aspect <= 0 || qFuzzyCompare(aspect, m_audienceAspect))
        return;
    m_audienceAspect = aspect;
    renderAroundLive();
}

QSize ServiceList::audienceSize() const
{
    return measuringSize(m_audienceAspect);
}

void ServiceList::freezeLive()
{
    // The live item stays as it is on screen until another item goes live (followLive), even if the operator
    // clicks one of its slides. Splitting a live reading again could put other verses under the reader, and a
    // setting that is read late must change nothing on screen (#611).
    if (m_live && m_live->item().source) {
        if (m_live->item().source->kind == ServiceItem::Kind::Scripture && m_frozenReading != m_live->itemId()) {
            // What its expansion warned about (a fallback, a cut passage), for keptLive to keep:
            // the item's warnings less those rendering it again gives.
            const std::optional<LiveItem> kept = keptLive(false);
            const LiveItem live = kept ? *kept : m_live->item();
            const QStringList rendered = liveItem(*live.source, live.song, m_songs ? m_songs->templates() : templateSet({}),
                                                  live.ccliLicense).warnings;
            m_keptWarnings.clear();
            for (const QString &w : live.warnings)
                if (!rendered.contains(w))
                    m_keptWarnings << w;
            m_frozenReading = live.id();
        }
        m_keptLive = m_live->itemId();
    }
}

void ServiceList::renderAroundLive()
{
    freezeLive();
    const std::optional<LiveItem> kept = keptLive(false);
    if (m_open) {
        rebuild(kept ? &*kept : nullptr);
        if (m_preflight)
            m_preflight->verifyNew(serviceAssets());
    }
    if (m_live)
        syncLiveService(kept, false);
}

// No service is open any more: stop checking its media and drop what was found.
void ServiceList::closeOpenService()
{
    m_open.reset();
    m_liveItems.clear();
    m_problems.clear();
    m_troubles.clear();
    m_selected = -1;
    clearEditPick();
    m_decks->watch({});
    closePreflight();   // last: it announces a change, which must find nothing open
}

void ServiceList::closePreflight()
{
    if (m_recheck)
        m_recheck->stop();
    if (m_preflight)
        m_preflight->forget();
}

void ServiceList::closeStore()
{
    closeOpenService();
    m_store.reset();
}

void ServiceList::licenseChanged(bool keepLive)
{
    if (keepLive)
        renderAroundLive();
    else
        refresh(true, LiveLicense::New);
}

void ServiceList::libraryChanged()
{
    if (m_otherCheck)
        m_otherCheck->cancel();
    closeOpenService();
    clearUnsavedReferences();
    dropKeptLive();
    m_shows = ShowSource::Service;
    if (m_live && !m_live->serviceId().isNull())
        m_live->clearService();
    Library *library = m_songs ? m_songs->library() : nullptr;
    m_store = library ? std::make_unique<ServiceStore>(*library) : nullptr;
    if (m_scripture)
        m_scripture->forget();   // another library's templates may share ids and revisions
    emit servicesChanged();
    // Back to the service the operator had open last time.
    m_lastService.open();
    if (!openService(m_lastService.value())) {
        announceService();
        emit selectionChanged();
    }
}

bool ServiceList::wentElsewhere() const
{
    // The operator can also select a song to edit it, without Show listing the song.
    return m_open || m_shows != ShowSource::Service || (m_songs && !m_songs->selectedId().isEmpty());
}

QVariantList ServiceList::services() const
{
    QVariantList list;
    if (!m_store)
        return list;
    for (const ServiceSummary &s : m_store->list()) {
        list.append(QVariantMap{{"id", braceless(s.id)}, {"title", s.title},
                                {"date", s.date.isValid() ? s.date.toString("d MMM yyyy") : QString()},
                                {"imported", s.imported}, {"backgroundId", s.defaultBackground.toString()}});
    }
    return list;
}

bool ServiceList::createService(const QString &title)
{
    if (!m_store) {
        setReport(tr("The service wasn't created: the library isn't open."));
        return false;
    }
    Service s;
    s.title = title.trimmed();
    s.date = QDate::currentDate();
    if (const ServiceStore::Result r = m_store->save(s); !r.ok) {
        setReport(r.busy ? busyReport(tr("The service wasn't created")) : r.error);
        return false;
    }
    emit servicesChanged();
    if (openService(braceless(s.id)))
        return true;
    setReport(tr("\"%1\" was created, but it couldn't be opened. Don't create it again: "
                 "click Cancel, then open it from the Services list.").arg(s.title));
    return false;
}

bool ServiceList::openService(const QString &id)
{
    QString warning;
    const bool opened = open(id, &warning);
    if (!warning.isEmpty())
        setReport(warning);
    return opened;
}

bool ServiceList::open(const QString &id, QString *warning, LiveCopy live)
{
    if (!m_store || id.isEmpty())
        return false;
    std::optional<Service> s = m_store->load(QUuid::fromString(id));
    if (!s)
        return false;
    if (!m_reportedCheck.isNull() && m_reportedCheck != s->id)
        dropReportedCheck();   // its run stops here, so it'll never say what it found
    if (!m_open || m_open->id != s->id)
        clearEditPick();
    m_open = std::move(s);
    m_selected = -1;
    m_shows = ShowSource::Service;
    if (const Library::WriteNow saved = m_songs->library()->setSetting(kLastServiceSetting, braceless(m_open->id));
        !saved.ok()) {
        *warning = saved.busy()
                      ? tr("Opened \"%1\", but it won't reopen next time: "
                           "the library is in use by another program.")
                            .arg(m_open->title)
                      : tr("Opened \"%1\", but it won't reopen next time: %2")
                            .arg(m_open->title, saved.error);
    }
    // Another program may have changed the live service (#176). Next follows its stored
    // order, but the live item stays as it's shown until it's taken live again.
    const bool isLive = m_live && m_live->serviceId() == m_open->id;
    const bool keep = isLive && live == LiveCopy::Keep;
    if (isLive) {
        const QUuid keptId = keep ? m_live->itemId() : QUuid();
        if (keptId != m_keptLive)
            letGoOfKeptReading();
        m_keptLive = keptId;
    }
    const std::optional<LiveItem> kept = keep ? keptLive(false) : std::nullopt;
    rebuild(kept ? &*kept : nullptr);
    startPreflight();
    if (keep)
        m_live->reloadService(m_open->id, m_liveItems, m_open->defaultBackground);
    // Opening the service that's live (again, or after a recovery) shows the live item, and
    // Show scrolls to its slide now the rows are there.
    if (const int index = openLiveIndex(); index >= 0)
        select(index);
    return true;
}

int ServiceList::openLiveIndex() const
{
    if (!m_open || !m_live || m_live->serviceId() != m_open->id)
        return -1;
    return int(findItem(m_open->items, m_live->itemId()));
}

bool ServiceList::openAdded(const QString &id)
{
    emit servicesChanged();
    QString warning;
    const bool opened = open(id, &warning, LiveCopy::Rebuild);
    if (!warning.isEmpty())
        setReport(warning);
    if (opened && m_live && m_open && m_live->serviceId() == m_open->id)
        syncLiveService();
    return opened;
}

void ServiceList::serviceReimported(const QString &id, bool openAfter)
{
    const QUuid uuid = QUuid::fromString(id);
    if (openAfter || isOpenService(uuid)) {
        openAdded(id);
        return;
    }
    if (const std::optional<Service> stored = m_store ? m_store->load(uuid) : std::nullopt)
        forgetRemovedReadings(*stored);
    emit servicesChanged();
    if (m_live && runningServiceId() == uuid) {
        dropKeptLive();   // a re-import takes in the stored copy, as openAdded does
        syncLiveService();
    }
}

bool ServiceList::renameService(const QString &serviceId, const QString &title)
{
    const QString trimmed = title.trimmed();
    if (trimmed.isEmpty())
        return false;
    if (!applyTo(
            QUuid::fromString(serviceId),
            [&](Service &s) {
                s.title = trimmed;
                return true;
            },
            tr("The service wasn't renamed: the library is in use by another program. Try again.")))
        return false;
    emit servicesChanged();
    return true;
}

bool ServiceList::removeService(const QString &serviceId)
{
    if (!m_store)
        return false;
    const QUuid uuid = QUuid::fromString(serviceId);
    if (const ServiceStore::Result r = m_store->remove(uuid); !r.ok) {
        setReport(r.busy ? busyReport(tr("The service wasn't deleted")) : r.error);
        return false;
    }
    if (m_otherCheck)
        m_otherCheck->cancel(uuid);
    m_unsavedReferences.removeIf([&](const UnsavedReference &u) { return u.service == uuid; });
    updateUnsavedReferences();
    if (isOpenService(uuid)) {
        closeOpenService();
        announceService();
        emit selectionChanged();
    }
    // This runs after the view closes. followLive runs on the view and must not find the
    // deleted service open.
    if (m_live && m_live->serviceId() == uuid)
        m_live->clearService();
    emit servicesChanged();
    return true;
}

bool ServiceList::addSong(const QString &songId, int at)
{
    if (!m_open)
        return false;
    const std::optional<Song> song = m_songs ? m_songs->loadSong(QUuid::fromString(songId)) : std::nullopt;
    if (!song) {
        setReport(tr("Nothing was added: that song is no longer in the library."));
        return false;
    }
    ServiceItem item;
    item.kind = ServiceItem::Kind::Song;
    item.title = song->title;
    item.ref = song->id;
    return insert(item, at);
}

bool ServiceList::addHeader(const QString &serviceId, const QString &title)
{
    if (!isOpen(serviceId) || title.trimmed().isEmpty())
        return false;
    ServiceItem item;
    item.kind = ServiceItem::Kind::Header;
    item.title = title.trimmed();
    return insert(item);
}

bool ServiceList::addText(const QString &serviceId, const QString &title, const QString &body)
{
    if (!isOpen(serviceId))
        return false;
    ServiceItem item;
    item.kind = ServiceItem::Kind::Text;
    item.title = title.trimmed().isEmpty() ? (body.trimmed().isEmpty() ? QStringLiteral("Blank") : QStringLiteral("Text"))
                                           : title.trimmed();
    item.body = body.trimmed();
    return insert(item);
}

bool ServiceList::addMedia(const QString &serviceId, const QString &assetId, const QString &title, int at)
{
    if (!isOpen(serviceId))
        return false;
    const QUuid asset = QUuid::fromString(assetId);
    if (asset.isNull())
        return false;
    ServiceItem item;
    item.kind = ServiceItem::Kind::Media;
    item.title = title.trimmed().isEmpty() ? QStringLiteral("Media") : title.trimmed();
    item.ref = asset;
    return insert(item, at);
}

bool ServiceList::addScripture(const QString &serviceId, const QString &reference, int at)
{
    if (!isOpen(serviceId))
        return false;
    const ReadReference read = readReference(reference);
    if (!read.ok()) {
        setReport(tr("Nothing was added: %1").arg(read.error));
        return false;
    }
    ServiceItem item;
    item.kind = ServiceItem::Kind::Scripture;
    visualis::setReadingReference(item, read);
    return insert(item, at);
}

bool ServiceList::addStoredPresentation(const QString &serviceId, const QString &presentationId, int at)
{
    if (!isOpen(serviceId))
        return false;
    Library *library = m_songs ? m_songs->library() : nullptr;
    const std::optional<Presentation> presentation =
        library ? PresentationStore(*library).load(QUuid::fromString(presentationId)) : std::nullopt;
    if (!presentation) {
        setReport(tr("Nothing was added: that presentation is no longer in the library."));
        return false;
    }
    ServiceItem item;
    item.kind = ServiceItem::Kind::Presentation;
    item.title = presentation->title;
    item.ref = presentation->id;
    return insert(item, at);
}

ServiceStore::Result ServiceList::addPresentation(const QString &serviceId, Presentation presentation,
                                                  const QStringList &partials, const Placement &where)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return {false, tr("No library is open.")};
    const QUuid service = QUuid::fromString(serviceId);
    if (service.isNull() || partials.size() != presentation.slides.size())
        return {false, tr("That isn't a service and slides Visualis can add.")};
    presentation.id = QUuid::createUuid();   // the item refers to it before it's written
    ServiceItem item;
    item.kind = ServiceItem::Kind::Presentation;
    item.title = presentation.title;
    item.ref = presentation.id;
    return insertInto(service, item, where, [&] {
        return PresentationStore(*library).publishAndWrite(presentation, partials);
    }, /*selectIt=*/false);
}

void ServiceList::reportPresentationNotSaved(PresentationSave save, const QString &title, const QString &why,
                                             const QString &advice)
{
    QString line;
    if (save == PresentationSave::Add)
        line = tr("The presentation \"%1\" wasn't added: %2").arg(title, why);
    else if (title.isEmpty())
        line = tr("The presentation wasn't re-imported: %1").arg(why);
    else
        line = tr("The presentation \"%1\" wasn't re-imported: %2").arg(title, why);
    setReport(line, detailsFor(line, advice));
}

void ServiceList::reportPresentationSaved(PresentationSave save, const QString &title, const QString &warnings)
{
    QString line;
    if (save == PresentationSave::Add)
        line = warnings.isEmpty() ? tr("The presentation \"%1\" was added.").arg(title)
                                  : tr("The presentation \"%1\" was added, with warnings.").arg(title);
    else
        line = warnings.isEmpty() ? tr("\"%1\" was re-imported from its deck.").arg(title)
                                  : tr("\"%1\" was re-imported from its deck, with warnings.").arg(title);
    setReport(line, detailsFor(line, warnings));
}

ServiceStore::Result ServiceList::replacePresentation(const QUuid &presentation, Presentation fresh,
                                                      const QStringList &partials)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return {false, tr("No library is open.")};
    const PresentationStore::Result r = PresentationStore(*library).replaceSlides(presentation, std::move(fresh), partials);
    if (!r.ok)
        return {false, r.error, r.busy};
    refresh(/*contentChanged=*/true);   // the items are the same, but their slides aren't
    return {};
}

void ServiceList::presentationsDeleted()
{
    refreshShownServices();
}

void ServiceList::refreshShownServices()
{
    if (m_open || (m_live && !m_live->serviceId().isNull()))
        refresh(true);
}

std::optional<DeckSource> ServiceList::deckSource(const QString &serviceId, const QString &itemId) const
{
    if (!isOpenService(QUuid::fromString(serviceId)))
        return std::nullopt;
    return m_decks->source(QUuid::fromString(itemId));
}

bool ServiceList::applyToKind(const QString &serviceId, const QString &itemId, ServiceItem::Kind kind,
                              const QString &wrongKind, const std::function<QString(ServiceItem &)> &edit,
                              const QString &busy)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) { return s.items[i].kind != kind ? wrongKind : edit(s.items[i]); },
        busy);
}

bool ServiceList::applyToReading(const QString &serviceId, const QString &itemId,
                                 const std::function<QString(ServiceItem &)> &edit, const QString &busy)
{
    return applyToKind(serviceId, itemId, ServiceItem::Kind::Scripture,
                       tr("Nothing was changed: that item isn't a reading."), edit, busy);
}

bool ServiceList::setReadingReference(const QString &serviceId, const QString &itemId, const QString &reference)
{
    const ReadReference read = readReference(reference);
    if (!read.ok()) {
        if (isOpen(serviceId))
            setReport(tr("The reference wasn't changed: %1").arg(read.error));
        return false;
    }
    if (!applyToReading(
            serviceId, itemId,
            [&](ServiceItem &item) {
                visualis::setReadingReference(item, read);
                return QString();
            },
            tr("The reference wasn't changed: the library is in use by another program. Try again.")))
        return false;
    m_unsavedReferences.removeIf([&](const UnsavedReference &u) { return u.reading == QUuid::fromString(itemId); });
    updateUnsavedReferences();
    return true;
}

std::optional<Service> ServiceList::serviceOfLiveItem(const QUuid &itemId) const
{
    if (!m_live || !m_store || m_live->itemId() != itemId)
        return std::nullopt;
    const QUuid id = runningServiceId();
    std::optional<Service> running = isOpenService(id) ? m_open : m_store->load(id);
    return running && findItem(running->items, itemId) >= 0 ? running : std::nullopt;
}

void ServiceList::reportUnsavedReference(const QString &itemId, const QString &title, const QString &typed)
{
    UnsavedReference unsaved{.reading = QUuid::fromString(itemId), .title = title};
    if (const std::optional<Service> service = serviceOfLiveItem(unsaved.reading)) {
        unsaved.service = service->id;
        unsaved.serviceTitle = service->title;
        unsaved.message = tr("The reference \"%1\" wasn't saved: its reading is live. Type it again and press Return to show it.");
    } else {
        unsaved.message = tr("The reference \"%1\" wasn't saved: its reading was removed.");
    }
    unsaved.message = unsaved.message.arg(typed.trimmed());
    qCWarning(lcServices).noquote() << unsaved.message;   // at quit, the log is all that's left of it
    m_unsavedReferences.removeIf([&](const UnsavedReference &u) { return u.reading == unsaved.reading; });
    m_unsavedReferences << unsaved;
    updateUnsavedReferences();
}

void ServiceList::clearUnsavedReferences()
{
    m_unsavedReferences.clear();
    updateUnsavedReferences();
}

void ServiceList::forgetRemovedReadings(const Service &stored)
{
    m_unsavedReferences.removeIf([&](const UnsavedReference &u) {
        return u.service == stored.id && findItem(stored.items, u.reading) < 0;
    });
    updateUnsavedReferences();
}

void ServiceList::updateUnsavedReferences()
{
    QStringList lines;
    for (const UnsavedReference &u : std::as_const(m_unsavedReferences)) {
        if (u.service.isNull())
            lines << tr("Reading \"%1\": %2").arg(u.title, u.message);
        else if (!isOpenService(u.service))
            lines << tr("Reading \"%1\" in \"%2\": %3").arg(u.title, u.serviceTitle, u.message);
        else if (m_unsavedReferences.size() > 1)
            lines << tr("Reading \"%1\": %2").arg(u.title, u.message);
        else
            lines << u.message;
    }
    const QString text = lines.join(u'\n');
    if (text == m_unsavedReferencesText)
        return;
    m_unsavedReferencesText = text;
    emit unsavedReferencesChanged();
}

bool ServiceList::setReadingTranslations(const QString &serviceId, const QString &itemId, const QStringList &abbrevs)
{
    return applyToReading(
        serviceId, itemId, [&](ServiceItem &item) {
            itempassage::setTranslations(item.passage, abbrevs);
            return QString();
        },
        tr("The translation wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::chooseReadingTranslation(const QString &serviceId, const QString &itemId, const QString &abbrev,
                                           bool chosen)
{
    // Applied to the reading as stored, so a change another program made meanwhile stays.
    const QString churchDefault = m_bibles ? m_bibles->defaultTranslation()
                                           : QString::fromLatin1(TranslationStore::kDefaultTranslation);
    return applyToReading(
        serviceId, itemId,
        [&](ServiceItem &item) {
            itempassage::chooseTranslation(item.passage, abbrev, chosen, churchDefault);
            return QString();
        },
        tr("The translation wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setReadingLayout(const QString &serviceId, const QString &itemId, const QString &layout)
{
    const std::optional<PassageLayout> chosen = itempassage::layoutFromName(layout);
    if (!chosen) {
        setReport(tr("Nothing was changed: there's no \"%1\" layout.").arg(layout));
        return false;
    }
    return applyToReading(
        serviceId, itemId,
        [&](ServiceItem &item) {
            itempassage::setLayout(item.passage, *chosen);
            return QString();
        },
        tr("The layout wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setReadingReferenceTemplate(const QString &serviceId, const QString &itemId,
                                              const QString &templateId)
{
    const QUuid chosen = QUuid::fromString(templateId);
    if (!templateId.isEmpty() && chosen.isNull()) {
        setReport(tr("Nothing was changed: that template id isn't valid."));
        return false;
    }
    return applyToReading(
        serviceId, itemId,
        [&](ServiceItem &item) {
            itempassage::setReferenceTemplate(item.passage, chosen);
            return QString();
        },
        tr("The reference template wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setReadingBreak(const QString &serviceId, const QString &itemId, const QString &verseId,
                                  bool startsSlide)
{
    if (verseId.isEmpty())
        return false;
    return applyToReading(
        serviceId, itemId,
        [&](ServiceItem &item) {
            if (itempassage::setBreak(item.passage, verseId, startsSlide ? SlideBreak::Before : SlideBreak::NotBefore))
                return QString();
            return tr("The slide break wasn't moved: a reading keeps at most %1 moved breaks. Reset them first.")
                .arg(itempassage::kMaxBreaks);
        },
        tr("The slide break wasn't moved: the library is in use by another program. Try again."));
}

bool ServiceList::resetReadingBreaks(const QString &serviceId, const QString &itemId)
{
    return applyToReading(
        serviceId, itemId,
        [&](ServiceItem &item) {
            itempassage::clearBreaks(item.passage);
            return QString();
        },
        tr("The slide breaks weren't reset: the library is in use by another program. Try again."));
}

bool ServiceList::setReadingPastedText(const QString &serviceId, const QString &itemId, const QString &abbrev,
                                       const QString &text)
{
    return applyToReading(
        serviceId, itemId,
        [&](ServiceItem &item) {
            const QString overCap = itempassage::setPastedText(item.passage, abbrev, text, readingReference(item));
            return overCap.isEmpty() ? overCap : tr("%1 It wasn't saved.").arg(overCap);
        },
        tr("The pasted %1 text wasn't saved: the library is in use by another program. Try again.")
            .arg(abbrev.toUpper()));
}

ScriptureExpansion ServiceList::expandScripture(const ServiceItem &item, const TemplateSet &templates) const
{
    const TranslationChoice church = m_bibles
        ? TranslationChoice{m_bibles->defaultTranslation(), m_bibles->fallbackTranslation()} : TranslationChoice{};
    const ScriptureExpansion made =
        m_scripture->expand(item, m_songs ? m_songs->library() : nullptr, templates, audienceSize(), church);
    if (m_bibles && m_scripture->takeUnreadable())
        m_bibles->readInstalledSoon();
    return made;
}

RenderedItem ServiceList::expandReading(const ServiceItem &item, const TemplateSet &templates) const
{
    RenderedItem r;
    if (m_scripture)
        r.expansion = expandScripture(item, templates);
    r.live = liveItem(item, r.expansion.song, templates, m_songs ? m_songs->ccliLicense() : QString());
    r.live.warnings = r.expansion.warnings + r.live.warnings;
    return r;
}

RenderedItem ServiceList::expandReading(const ServiceItem &item) const
{
    return expandReading(item, m_songs ? m_songs->templates() : templateSet({}));
}

std::optional<RenderedItem> ServiceList::reading(const QUuid &itemId) const
{
    const qsizetype i = m_open ? findItem(m_open->items, itemId) : -1;
    if (i < 0 || m_open->items[i].kind != ServiceItem::Kind::Scripture)
        return std::nullopt;
    // The expander keeps each expansion, so this is the one the service's slides came from.
    return expandReading(m_open->items[i]);
}

bool ServiceList::linkSong(const QString &serviceId, const QString &itemId, const QString &songId)
{
    return linkSongImpl(serviceId, itemId, songId, /*allowRelink=*/false, /*keptInLibrary=*/false);
}

bool ServiceList::linkPastedSong(const QString &serviceId, const QString &itemId, const QString &songId)
{
    return linkSongImpl(serviceId, itemId, songId, /*allowRelink=*/false, /*keptInLibrary=*/true);
}

bool ServiceList::relinkSong(const QString &serviceId, const QString &itemId, const QString &songId)
{
    return linkSongImpl(serviceId, itemId, songId, /*allowRelink=*/true, /*keptInLibrary=*/false);
}

bool ServiceList::linkSongImpl(const QString &serviceId, const QString &itemId, const QString &songId,
                               bool allowRelink, bool keptInLibrary)
{
    const QUuid songUuid = QUuid::fromString(songId);
    QString pastedTitle;
    if (keptInLibrary && m_songs) {
        if (m_songs->selectedId() == songId && !m_songs->selectedTitle().isEmpty())
            pastedTitle = m_songs->selectedTitle();
        else if (const std::optional<Song> pasted = m_songs->loadSong(songUuid))
            pastedTitle = pasted->title;
    }
    const QString keptNote = pastedTitle.isEmpty()
        ? QString()
        : tr(" \"%1\" was kept in the song library.").arg(pastedTitle);
    auto refuse = [&](const QString &reason) {
        if (!reason.isEmpty())
            setReport(reason + keptNote);
        return false;
    };

    if (!m_open || braceless(m_open->id) != serviceId) {
        return refuse(m_open ? tr("Nothing was changed: a different service is open now.")
                             : tr("Nothing was changed: no service is open now."));
    }
    const QUuid itemUuid = QUuid::fromString(itemId);
    if (findItem(m_open->items, itemUuid) < 0)
        return refuse(tr("Nothing was changed: that item is no longer in the service."));
    if (!m_songs || !m_songs->library())
        return false;
    Library *library = m_songs->library();
    QString refusal;
    bool songGone = false;
    QString title;
    QStringList missing;
    QList<QUuid> relinked;
    // The item, the song, and who holds the Planning Center id, all read under the lock and
    // saved in one transaction: the link is never left on no song.
    const bool linked = applyTo(
        m_open->id,
        [&](const Service &current) -> std::optional<ServiceStore::Decision> {
            Service s = current;
            auto item = std::find_if(s.items.begin(), s.items.end(), [&](const ServiceItem &i) { return i.id == itemUuid; });
            if (item == s.items.end()) {
                refusal = tr("That item was taken out of the service by another program.");
                return std::nullopt;
            }
            if (!allowRelink && item->kind == ServiceItem::Kind::Song) {
                refusal = tr("Nothing was changed: that item is already linked to a song.");
                return std::nullopt;
            }
            if (item->kind != ServiceItem::Kind::Placeholder && item->kind != ServiceItem::Kind::Song) {
                refusal = tr("Nothing was changed: that item can't be linked to a song.");
                return std::nullopt;
            }
            const SongStore songs(*library);
            const std::optional<Song> song = songs.load(songUuid);
            if (!song) {
                refusal = tr("That song is no longer in the library.");
                songGone = true;
                return std::nullopt;
            }
            // The Planning Center id moves to the chosen song, so a wrong link (by title, last
            // week) doesn't stick, and next week matches this one at once.
            QList<Song> changes;
            if (const std::optional<PcoSong> pco = snapshotSong(item->importSnapshot))
                changes = relinkChanges(songs, *song, *pco);
            ServiceItem next = linkedItem(*item, *song);
            next.title = song->title;
            missing = unmatchedLabels(next, *song);
            title = song->title;
            *item = next;
            relinked.clear();
            for (const Song &c : changes)
                relinked << c.id;
            ServiceStore::AlsoWrite also;
            if (!changes.isEmpty()) {
                also = [library, changes, keptNote] {
                    SongStore songs(*library);
                    for (const Song &c : changes) {   // the holders first, then the chosen song
                        if (const SongStore::Result r = songs.updatePcoLink(c); !r.ok)
                            return r.error + keptNote;
                    }
                    return QString();
                };
            }
            return ServiceStore::Decision{s, also};
        },
        tr("The song wasn't linked: the library is in use by another program. Try again.") + keptNote);
    if (!linked) {
        if (!refusal.isEmpty())
            setReport(songGone ? refusal : refusal + keptNote);
        else if (!keptNote.isEmpty() && !m_report.isEmpty() && !m_report.endsWith(keptNote))
            setReport(m_report + keptNote);
        return false;
    }
    m_songs->songsWritten(relinked);
    if (!missing.isEmpty())
        setReport(tr("No group for %1 in \"%2\".").arg(missing.join(QStringLiteral(", ")), title));
    for (int n = 0; n < m_open->items.size(); ++n) {
        if (m_open->items[n].id == itemUuid) {
            select(n);
            break;
        }
    }
    return true;
}

bool ServiceList::leaveBlank(const QString &serviceId, const QString &itemId)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const bool blanked = applyToOpenItem(
        itemUuid,
        [](Service &s, qsizetype i) {
            ServiceItem &item = s.items[i];
            if (item.kind != ServiceItem::Kind::Placeholder)
                return tr("Nothing was changed: that item can't be left blank.");
            item.kind = ServiceItem::Kind::Text;   // an empty text item is one blank slide
            item.ref = QUuid();
            item.arrangement = QUuid();
            item.body.clear();
            return QString();
        },
        tr("The item wasn't left blank: the library is in use by another program. Try again."));
    if (!blanked)
        return false;
    for (int n = 0; n < m_open->items.size(); ++n) {
        if (m_open->items[n].id == itemUuid) {
            select(n);
            break;
        }
    }
    return true;
}

bool ServiceList::setItemTemplate(const QString &serviceId, const QString &itemId, const QString &templateId)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const QUuid chosen = QUuid::fromString(templateId);
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            overrides::setTemplate(s.items[i].overrides, chosen);
            return QString();
        },
        tr("The template wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setItemLowerThirdRoute(const QString &serviceId, const QString &itemId, const QString &route)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    std::optional<LowerThirdRoute> chosen;
    if (!route.isEmpty()) {
        chosen = lowerThirdRouteFromName(route);
        if (!chosen) {
            setReport(tr("Nothing was changed: that isn't an output choice for a lower third."));
            return false;
        }
    }
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            overrides::setLowerThirdRoute(s.items[i].overrides, chosen);
            return QString();
        },
        tr("The output choice wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setItemPlannedLength(const QString &serviceId, const QString &itemId, int seconds)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const std::optional<int> chosen = validPlannedSeconds(seconds);
    if (seconds != 0 && !chosen) {
        setReport(tr("Nothing was changed: a planned length is between 1 second and 24 hours."));
        return false;
    }
    const QString busy = tr("The planned length wasn't changed: the library is in use by another program. Try again.");
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            if (s.items[i].kind == ServiceItem::Kind::Header)
                return tr("Nothing was changed: a header has no planned length.");
            overrides::setOwnPlannedSeconds(s.items[i].overrides, chosen);
            return QString();
        },
        busy);
}

bool ServiceList::setItemAdvance(const QString &serviceId, const QString &itemId, int seconds, const QString &then)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    std::optional<SlideAdvance> chosen;
    if (seconds != 0) {
        const auto after = advanceThenFromName(then);
        if (!validAdvanceSeconds(seconds) || !after) {
            setReport(after ? tr("Nothing was changed: a slide can stay for 1 second to 1 hour.")
                            : tr("Nothing was changed: that isn't a choice for after the last slide."));
            return false;
        }
        chosen = SlideAdvance{seconds, *after};
    }
    const QString busy = tr("The slide timer wasn't changed: the library is in use by another program. Try again.");
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            if (s.items[i].kind == ServiceItem::Kind::Header)
                return tr("Nothing was changed: a header has no slides.");
            overrides::setSlideAdvance(s.items[i].overrides, chosen);
            return QString();
        },
        busy);
}

bool ServiceList::editSlides(const QUuid &itemId, const QStringList &slideKeys,
                             const std::function<void(QJsonObject &, const QString &)> &edit, const QString &busy,
                             const std::function<QString(const QJsonObject &)> &refusal)
{
    QSet<QString> inItem;
    for (const LiveSlide &s : shownSlides(m_liveItems.value(findItem(m_open->items, itemId))))
        inItem << itemSlideKey(s);
    const bool known = !slideKeys.isEmpty()
        && std::ranges::all_of(slideKeys, [&](const QString &key) { return inItem.contains(key); });
    return applyToOpenItem(
        itemId,
        [&](Service &s, qsizetype i) {
            QJsonObject &overrides = s.items[i].overrides;
            if (const QString why = refusal ? refusal(overrides) : QString(); !why.isEmpty())
                return why;
            if (!known)
                return tr("Nothing was changed: the slide is no longer in the item.");
            for (const QString &key : slideKeys)
                edit(overrides, key);
            return QString();
        },
        busy);
}

bool ServiceList::setSlideTime(const QString &serviceId, const QString &itemId, const QStringList &slideKeys, int seconds)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const auto chosen = validAdvanceSeconds(seconds);
    if (seconds != 0 && !chosen) {
        setReport(tr("Nothing was changed: a slide can stay for 1 second to 1 hour."));
        return false;
    }
    return editSlides(
        itemUuid, slideKeys,
        [&](QJsonObject &overrides, const QString &key) { overrides::setOwnSlideSeconds(overrides, key, chosen); },
        tr("The time on screen wasn't changed: the library is in use by another program. Try again."),
        [](const QJsonObject &overrides) {
            return overrides::slideAdvance(overrides) ? QString()
                                                      : tr("Nothing was changed: the item has no slide timer.");
        });
}

bool ServiceList::setSlideMacro(const QString &serviceId, const QString &itemId, const QStringList &slideKeys,
                                const QString &macroId, const QString &macroName)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    std::optional<overrides::NamedRef> chosen;
    if (!macroId.isEmpty()) {
        chosen = overrides::NamedRef{QUuid::fromString(macroId), macroName};
        if (chosen->id.isNull()) {
            setReport(tr("Nothing was changed: that isn't a macro."));
            return false;
        }
    }
    return editSlides(
        itemUuid, slideKeys,
        [&](QJsonObject &overrides, const QString &key) { overrides::setSlideMacro(overrides, key, chosen); },
        tr("The slide's macro wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setItemBackground(const QString &serviceId, const QString &itemId, const QString &backgroundId)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const std::optional<BackgroundRef> chosen = parseBackground(backgroundId);
    if (!chosen) {
        setReport(tr("Nothing was changed: that isn't a background."));
        return false;
    }
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            if (!canHaveBackground(s.items[i]))
                return tr("Nothing was changed: that item can't have a background.");
            overrides::setBackground(s.items[i].overrides, *chosen);
            return QString();
        },
        tr("The background wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setItemArrangement(const QString &serviceId, const QString &itemId, const QString &arrangementId)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const QUuid chosen = QUuid::fromString(arrangementId);
    if (!arrangementId.isEmpty() && chosen.isNull()) {
        setReport(tr("Nothing was changed: that arrangement id isn't valid."));
        return false;
    }
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            if (s.items[i].kind != ServiceItem::Kind::Song)
                return tr("Nothing was changed: only songs have arrangements.");
            s.items[i].arrangement = chosen;
            s.items[i].customSequence.clear();
            return QString();
        },
        tr("The arrangement wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::setItemOrder(const QString &serviceId, const QString &itemId, const QStringList &labels)
{
    return applyToOpenItem(
        requireItem(serviceId, itemId),
        [&](Service &s, qsizetype i) {
            if (s.items[i].kind != ServiceItem::Kind::Song)
                return tr("Nothing was changed: only songs have an order.");
            s.items[i].customSequence = labels;
            return QString();
        },
        tr("The order wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::itemArrangementInfo(const QString &serviceId, const QString &itemId,
                                      QString *arrangementId, QStringList *customSequence) const
{
    if (!m_open || braceless(m_open->id) != serviceId)
        return false;
    const qsizetype idx = findItem(m_open->items, QUuid::fromString(itemId));
    if (idx < 0 || m_open->items[idx].kind != ServiceItem::Kind::Song)
        return false;
    if (arrangementId)
        *arrangementId = braceless(m_open->items[idx].arrangement);
    if (customSequence)
        *customSequence = m_open->items[idx].customSequence;
    return true;
}

QStringList ServiceList::arrangementUsedBy(const QString &songId, const QString &arrangementId, bool isDefault) const
{
    const QUuid song = QUuid::fromString(songId), arrangement = QUuid::fromString(arrangementId);
    if (!m_open || song.isNull() || arrangement.isNull())
        return {};
    QStringList titles;
    for (const ServiceItem &item : m_open->items) {
        // Planning Center's order for the day replaces the arrangement.
        if (item.kind != ServiceItem::Kind::Song || item.ref != song || !item.customSequence.isEmpty())
            continue;
        if (item.arrangement == arrangement || (isDefault && item.arrangement.isNull()))
            titles << item.title;
    }
    return titles;
}

bool ServiceList::isOpenService(const QUuid &id) const
{
    return m_open && m_open->id == id;
}

bool ServiceList::isOpen(const QString &serviceId)
{
    if (m_open && braceless(m_open->id) == serviceId)
        return true;
    setReport(m_open ? tr("Nothing was changed: a different service is open now.")
                     : tr("Nothing was changed: no service is open now."));
    return false;
}

QUuid ServiceList::requireItem(const QString &serviceId, const QString &itemId)
{
    if (!isOpen(serviceId))
        return {};
    const QUuid uuid = QUuid::fromString(itemId);
    if (findItem(m_open->items, uuid) >= 0)
        return uuid;
    setReport(tr("Nothing was changed: that item is no longer in the service."));
    return {};
}

bool ServiceList::relinkItem(const QString &serviceId, const QString &itemId, const QString &assetId)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    const QUuid asset = QUuid::fromString(assetId);
    if (itemUuid.isNull() || asset.isNull())
        return false;
    const ItemPreflight problem = m_problems.value(itemUuid);
    if (!problem.canRelink || problem.brokenAsset.isNull()) {
        setReport(tr("Nothing was changed: that item has no missing media of its own."));
        return false;
    }
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            if (!matchesBrokenOwnMedia(s.items[i], problem))
                return tr("Nothing was changed: that item no longer has that missing media.");
            if (problem.brokenTarget == ItemPreflight::OwnMedia::Media) {
                s.items[i].ref = asset;
                return QString();
            }
            overrides::setBackground(s.items[i].overrides, BackgroundRef::media(asset));
            return QString();
        },
        tr("The media wasn't relinked: the library is in use by another program. Try again."));
}

bool ServiceList::fillWithMedia(const QString &serviceId, const QString &itemId, const QString &assetId)
{
    return giveFile(serviceId, itemId, assetId, [](const ServiceItem &) { return QString(); });
}

bool ServiceList::giveFile(const QString &serviceId, const QString &itemId, const QString &assetId,
                           const std::function<QString(const ServiceItem &)> &refusal, const QString &gone)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    const QUuid asset = QUuid::fromString(assetId);
    // Asks the library itself, because an import can add files that MediaLibrary hasn't read yet.
    if (!library || asset.isNull() || !MediaStore(*library).load(asset)) {
        setReport(tr("Nothing was changed: that file isn't in the library."));
        return false;
    }
    return applyToItem(
        QUuid::fromString(serviceId), QUuid::fromString(itemId),
        [&](Service &s, qsizetype i) {
            if (!canTakeMedia(s.items[i]))
                return cantTakeMedia(s.items[i]);
            if (const QString why = refusal(s.items[i]); !why.isEmpty())
                return why;
            setItemMedia(s.items[i], asset);
            return QString();
        },
        tr("The item wasn't given the file: the library is in use by another program. Try again."), gone);
}

bool ServiceList::clearItemMedia(const QString &serviceId, const QString &itemId)
{
    return applyToItem(
        QUuid::fromString(serviceId), QUuid::fromString(itemId),
        [&](Service &s, qsizetype i) {
            if (!canClearMedia(s.items[i]))
                return tr("Nothing was changed: \"%1\" has no file to take back.").arg(s.items[i].title);
            visualis::clearItemMedia(s.items[i]);
            return QString();
        },
        tr("The file wasn't cleared: the library is in use by another program. Try again."));
}

bool ServiceList::importIntoItem(const QString &serviceId, const QString &itemId, const QUrl &file)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const ServiceItem item = m_open->items[findItem(m_open->items, itemUuid)];   // as it is at the drop
    if (!canTakeMedia(item)) {
        setReport(cantTakeMedia(item));
        return false;
    }
    const QString title = item.title, name = file.fileName();
    const QString notGiven = tr("\"%1\" wasn't given \"%2\": ").arg(title, name);
    const bool wasOnAir = m_live && mediaItemOnAir(*m_live) == itemId;   // then the operator was asked
    const auto fill = [self = QPointer(this), serviceId, itemId, item, title, notGiven,
                       wasOnAir](const MediaLibrary::ImportOutcome &outcome) {
        if (!self)
            return QString();
        self->dropProgressReport();
        if (outcome.assets.isEmpty()) {
            self->setReport(notGiven + outcome.why);
            return QString();
        }
        // The operator may have changed the item or taken it live during the import. That choice is newer.
        const auto refusal = [&](const ServiceItem &now) {
            if (!sameLink(now, item))
                return notGiven + tr("the item was changed during the import. The file is in the library.");
            if (!wasOnAir && self->m_live && mediaItemOnAir(*self->m_live) == itemId)
                return notGiven + tr("the item went live during the import. The file is in the library.");
            return QString();
        };
        const QString gone = notGiven + tr("the item is no longer in the service. The file is in the library.");
        return (self->giveFile(serviceId, itemId, braceless(outcome.assets.first()), refusal, gone)
                    ? tr("\"%1\" in the service shows it now.")
                    : tr("\"%1\" in the service wasn't given it."))
            .arg(title);
    };
    if (!m_mediaLibrary || !m_mediaLibrary->importFiles({file}, fill)) {
        setReport(notGiven + (m_mediaLibrary && m_mediaLibrary->importing()
                                  ? tr("another import is running. Try again when it's done.")
                                  : tr("it can't be imported.")));
        return false;
    }
    setReport(tr("Importing \"%1\" for \"%2\"…").arg(name, title), {}, /*inProgress=*/true);
    return true;
}

bool ServiceList::removeMissingMedia(const QString &serviceId, const QString &itemId)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    const ItemPreflight problem = m_problems.value(itemUuid);
    if (!problem.canRelink || problem.brokenAsset.isNull()) {
        setReport(tr("Nothing was changed: that item has no missing media of its own."));
        return false;
    }
    return applyToOpenItem(
        itemUuid,
        [&](Service &s, qsizetype i) {
            if (!matchesBrokenOwnMedia(s.items[i], problem))
                return tr("Nothing was changed: that item no longer has that missing media.");
            if (problem.brokenTarget == ItemPreflight::OwnMedia::Media) {
                if (canClearMedia(s.items[i]))
                    visualis::clearItemMedia(s.items[i]);   // removing it would lose its link to the plan (#622)
                else
                    s.items.removeAt(i);
                return QString();
            }
            overrides::setBackground(s.items[i].overrides, {});
            return QString();
        },
        tr("The missing media wasn't removed: the library is in use by another program. Try again."));
}

bool ServiceList::relinkServiceBackground(const QString &serviceId, const QString &assetId)
{
    return !QUuid::fromString(assetId).isNull() && setServiceBackground(serviceId, assetId);
}

bool ServiceList::removeServiceBackground(const QString &serviceId)
{
    return setServiceBackground(serviceId, {});
}

bool ServiceList::applyToOpenItem(const QUuid &itemId, const std::function<QString(Service &, qsizetype)> &edit,
                                  const QString &busy)
{
    return m_open && applyToItem(m_open->id, itemId, edit, busy);
}

bool ServiceList::applyToItem(const QUuid &serviceId, const QUuid &itemId,
                              const std::function<QString(Service &, qsizetype)> &edit, const QString &busy,
                              const QString &gone)
{
    if (itemId.isNull())
        return false;
    QString refusal;
    const bool saved = applyTo(
        serviceId,
        [&](Service &s) {
            const qsizetype i = findItem(s.items, itemId);
            if (i < 0) {
                refusal = gone.isEmpty() ? tr("Nothing was changed: that item is no longer in the service.") : gone;
                return false;
            }
            refusal = edit(s, i);
            return refusal.isEmpty();
        },
        busy);
    if (!saved && !refusal.isEmpty())
        setReport(refusal);
    else if (saved && m_report == busy)
        setReport({});   // the try again worked
    return saved;
}

bool ServiceList::setServiceBackground(const QString &serviceId, const QString &backgroundId)
{
    const std::optional<BackgroundRef> chosen = parseBackground(backgroundId);
    if (!chosen) {
        setReport(tr("Nothing was changed: that isn't a background."));
        return false;
    }
    if (!applyTo(
            QUuid::fromString(serviceId),
            [&](Service &s) {
                s.defaultBackground = *chosen;
                return true;
            },
            tr("The default background wasn't changed: the library is in use by another program. Try again.")))
        return false;
    emit servicesChanged();
    return true;
}

bool ServiceList::applyTo(const QUuid &id, const std::function<bool(Service &)> &edit, const QString &busy)
{
    return applyTo(
        id,
        [&](const Service &current) -> std::optional<ServiceStore::Decision> {
            Service s = current;
            if (!edit(s))
                return std::nullopt;
            return ServiceStore::Decision{s, {}};
        },
        busy);
}

bool ServiceList::applyTo(const QUuid &id, const ServiceStore::Decide &decide, const QString &busy)
{
    const ServiceStore::Result r = applyToStored(id, decide);
    // When a decision declines without a message, keep the current report on screen.
    if (!r.ok && (r.busy || !r.error.isEmpty()))
        setReport(r.busy ? busy : r.error);
    return r.ok;
}

ServiceStore::Result ServiceList::applyToStored(const QUuid &id, const ServiceStore::Decide &decide)
{
    if (!m_store)
        return {false, tr("No library is open.")};
    Service saved;
    std::optional<ServiceItem> keptBefore;   // the kept live item as stored before this edit
    const ServiceStore::Result r = m_store->applyWithoutWaiting(
        id,
        [&](const Service &current) {
            const qsizetype i = findItem(current.items, m_keptLive);
            keptBefore = i >= 0 ? std::optional(current.items[i]) : std::nullopt;
            return decide(current);
        },
        &saved);
    if (!r.ok)
        return r;
    // An edit that changes or removes the kept live item takes in the item as stored, as an
    // edit of any live item does; what another program changed before doesn't count. A planned
    // length (#562), a slide timer (#377) or a slide's macro (#604) changes nothing on screen, so the
    // item stays kept.
    if (const qsizetype i = findItem(saved.items, m_keptLive); keptBefore && (i < 0 || saved.items[i] != *keptBefore)) {
        if (m_live && i >= 0 && onlyRunSettingsDiffer(*keptBefore, saved.items[i]))
            m_live->updateRunSettings(saved.items[i]);
        else
            dropKeptLive();   // also so the next Bibles change freezes the edited reading again
    }
    if (!isOpenService(id)) {
        // The live service need not be open. LiveState follows its stored copy and keeps the
        // current screen.
        if (m_live && runningServiceId() == id)
            syncLiveService(keptLive(false), false);
        emit storedServiceChanged(id);
        return r;
    }
    // Another program may have changed the list, so the selection tracks its item by id.
    const QUuid selectedId = m_selected >= 0 && m_selected < m_open->items.size() ? m_open->items[m_selected].id : QUuid();
    m_open = saved;
    m_selected = -1;
    for (int n = 0; !selectedId.isNull() && n < m_open->items.size(); ++n) {
        if (m_open->items[n].id == selectedId) {
            m_selected = n;
            break;
        }
    }
    refresh(/*contentChanged=*/false);
    return r;
}

bool ServiceList::insert(ServiceItem item, int at)
{
    if (!m_open)
        return false;
    const std::optional<Placement> where = placementFor(braceless(m_open->id), at);
    if (!where)
        return false;
    const ServiceStore::Result r = insertInto(m_open->id, std::move(item), *where, {}, /*selectIt=*/true);
    if (!r.ok && (r.busy || !r.error.isEmpty()))
        setReport(r.busy ? tr("Nothing was added: the library is in use by another program. Try again.") : r.error);
    return r.ok;
}

std::optional<ServiceList::Placement> ServiceList::placementFor(const QString &serviceId, int at) const
{
    if (!m_open || braceless(m_open->id) != serviceId)
        return Placement{};
    if (at < -1 || at > m_open->items.size())
        return std::nullopt;
    if (at < 0)
        at = m_selected >= 0 ? m_selected + 1 : int(m_open->items.size());
    if (at == m_open->items.size())
        return Placement{};   // the end, below anything added meanwhile
    return Placement{false, at > 0 ? m_open->items[at - 1].id : QUuid()};
}

ServiceStore::Result ServiceList::insertInto(const QUuid &service, ServiceItem item, const Placement &where,
                                             const ServiceStore::AlsoWrite &also, bool selectIt)
{
    item.id = QUuid::createUuid();
    const ServiceStore::Result r = applyToStored(service, [&](const Service &current) {
        Service s = current;
        // By id: the list may have changed since `where` was worked out.
        const qsizetype i = where.atEnd        ? s.items.size()
                            : where.after.isNull() ? 0
                                                   : insertionIndex(s.items, where.after, /*afterAnchor=*/true, s.items.size());
        s.items.insert(i, item);
        return std::optional(ServiceStore::Decision{s, also});
    });
    if (r.ok && isOpenService(service)) {
        if (const qsizetype n = findItem(m_open->items, item.id); n >= 0) {
            unfoldSectionOf(int(n));   // so it shows, selected or not (#304)
            if (selectIt)
                select(int(n));
        }
    }
    return r;
}

void ServiceList::unfoldSectionOf(int index)
{
    if (m_open->items[index].kind == ServiceItem::Kind::Header)
        return;   // a header starts its own section and always shows
    for (int i = index - 1; i >= 0; --i) {
        if (m_open->items[i].kind == ServiceItem::Kind::Header) {
            setCollapsed(braceless(m_open->items[i].id), false);
            return;
        }
    }
}

bool ServiceList::removeItem(const QString &serviceId, const QString &itemId)
{
    const QUuid itemUuid = requireItem(serviceId, itemId);
    if (itemUuid.isNull())
        return false;
    return applyToOpenItem(
        itemUuid,
        [](Service &s, qsizetype i) {
            s.items.removeAt(i);
            return QString();
        },
        tr("The item wasn't removed: the library is in use by another program. Try again."));
}

bool ServiceList::setHeaderColor(const QString &serviceId, const QString &itemId, const QString &color)
{
    const std::optional<QString> chosen = storedColor(color);
    if (!chosen) {
        setReport(tr("The header color wasn't changed: \"%1\" isn't a color.").arg(color));
        return false;
    }
    return applyToKind(
        serviceId, itemId, ServiceItem::Kind::Header, tr("Nothing was changed: that item isn't a header."),
        [&](ServiceItem &item) {
            item.color = *chosen;
            return QString();
        },
        tr("The header color wasn't changed: the library is in use by another program. Try again."));
}

bool ServiceList::renameHeader(const QString &serviceId, const QString &itemId, const QString &title)
{
    const QString trimmed = title.trimmed();
    if (trimmed.isEmpty())
        return false;
    return applyToKind(
        serviceId, itemId, ServiceItem::Kind::Header, tr("Nothing was changed: that item isn't a header."),
        [&](ServiceItem &item) {
            item.title = trimmed;
            return QString();
        },
        tr("The header wasn't renamed: the library is in use by another program. Try again."));
}

bool ServiceList::editText(const QString &serviceId, const QString &itemId, const QString &title, const QString &body)
{
    const QString trimmedTitle = title.trimmed();
    const QString trimmedBody = body.trimmed();
    const QString effectiveTitle = trimmedTitle.isEmpty()
                                       ? (trimmedBody.isEmpty() ? QStringLiteral("Blank") : QStringLiteral("Text"))
                                       : trimmedTitle;
    return applyToKind(
        serviceId, itemId, ServiceItem::Kind::Text, tr("Nothing was changed: that item isn't a text item."),
        [&](ServiceItem &item) {
            item.title = effectiveTitle;
            item.body = trimmedBody;
            return QString();
        },
        tr("The text item wasn't saved: the library is in use by another program. Try again."));
}

bool ServiceList::moveItem(int from, int to)
{
    if (!m_open)
        return false;
    const int n = int(m_open->items.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to)
        return false;
    // By id in the service as stored: another program may have changed it since it opened.
    const QUuid itemId = m_open->items[from].id;
    const QUuid targetId = m_open->items[to].id;
    const bool afterTarget = to > from;
    const bool moved = applyToOpenItem(
        itemId,
        [&](Service &s, qsizetype src) {
            qsizetype dst = insertionIndex(s.items, targetId, afterTarget, to);
            if (src < dst)
                --dst;
            const ServiceItem item = s.items.takeAt(src);
            s.items.insert(dst, item);
            return QString();
        },
        tr("The item wasn't moved: the library is in use by another program. Try again."));
    if (moved) {
        if (const qsizetype at = findItem(m_open->items, itemId); at >= 0)
            unfoldSectionOf(int(at));
    }
    return moved;
}

void ServiceList::select(int index)
{
    setSelection(index);
    emit itemPicked(m_selected);
}

void ServiceList::pick(int index)
{
    select(index);
    m_pickedReadingId = selectedReadingId();
    m_pickedSongId = selectedSongId();
    emit operatorPicked(m_selected);
}

QVariantMap ServiceList::takeEditTarget(const QString &targetMode, const QString &currentMode,
                                        bool targetAvailable, bool hasSongOpen)
{
    const bool enteringEditor = (targetMode == QLatin1String("edit") || targetMode == QLatin1String("reflow"))
                                && targetMode != currentMode;
    if (!enteringEditor || !targetAvailable)
        return {{"kind", QString()}, {"id", QString()}};
    const QString pickedReading = std::exchange(m_pickedReadingId, {});
    if (!pickedReading.isEmpty() && pickedReading == selectedReadingId()) {
        m_pickedSongId.clear();
        return {{"kind", QStringLiteral("reading")}, {"id", pickedReading}};
    }
    const QString gridSong = inGrid() ? selectedSongId() : QString();
    const QString pickedSong = std::exchange(m_pickedSongId, {});
    if (!gridSong.isEmpty() && (gridSong == pickedSong || !hasSongOpen))
        return {{"kind", QStringLiteral("song")}, {"id", gridSong}};
    return {{"kind", QString()}, {"id", QString()}};
}

QVariantMap ServiceList::takeOperatorPick()
{
    const QString reading = std::exchange(m_pickedReadingId, {});
    const QString song = std::exchange(m_pickedSongId, {});
    if (!reading.isEmpty())
        return {{"kind", QStringLiteral("reading")}, {"id", reading}};
    if (!song.isEmpty())
        return {{"kind", QStringLiteral("song")}, {"id", song}};
    return {{"kind", QString()}, {"id", QString()}};
}

void ServiceList::clearEditPick()
{
    m_pickedSongId.clear();
    m_pickedReadingId.clear();
}

bool ServiceList::goLive(int index, int slide)
{
    if (!m_open || !m_live)
        return false;
    // Always the items as shown, even when this service is already live: another program
    // may have changed it since LiveState last took its items (#176).
    return m_live->goToServiceItem(m_open->id, m_liveItems, m_open->defaultBackground, index, slide);
}

bool ServiceList::takeSelectedLive(bool patternOnAudience)
{
    const bool slideIsLive = m_selected >= 0 && m_selected == openLiveIndex() && m_live->slideIndex() >= 0;
    if (!slideIsLive)
        return goLive(m_selected);
    const LiveMark::State mark = LiveMark::stateOf(*m_live);
    if (!patternOnAudience && (mark == LiveMark::Live || mark == LiveMark::Stream))
        return false;
    // This does the same as a click on the live slide's tile. LiveState has the item even if its song
    // was deleted.
    if (!m_live->goToSlide(m_live->slideIndex()))
        return false;
    // This logs only the title and slide number, as LiveState does (#355).
    const QString title = m_live->songTitle().isEmpty() ? QStringLiteral("(untitled)") : m_live->songTitle();
    qCInfo(lcServices).noquote() << QStringLiteral("live: \"%1\" (slide %2/%3), Return pressed")
                                        .arg(title, QString::number(m_live->slideIndex() + 1),
                                             QString::number(m_live->slides().size()));
    return true;
}

void ServiceList::syncLiveService()
{
    syncLiveService(std::nullopt, true);
}

void ServiceList::syncLiveService(const std::optional<LiveItem> &keep, bool render)
{
    if (!m_live)
        return;
    const QUuid liveId = runningServiceId();
    if (liveId.isNull())
        return;
    QList<LiveItem> items;
    BackgroundRef background;
    if (m_open && m_open->id == liveId) {
        items = m_liveItems;   // the kept item is in already (rebuild)
        background = m_open->defaultBackground;
    } else if (const std::optional<Service> s = m_store ? m_store->load(liveId) : std::nullopt) {
        items = buildLiveItems(*s);
        keepIn(items, keep ? &*keep : nullptr);
        background = s->defaultBackground;
    } else {
        return;
    }
    // A kept item stays exactly as on screen through a service edit; rendered again after a
    // song or template change, it's swapped in as any live item is.
    if (keep && !render)
        m_live->reloadService(liveId, items, background);
    else
        m_live->setService(liveId, items, background);
}

QUuid ServiceList::runningServiceId() const
{
    return !m_live->liveServiceId().isNull() ? m_live->liveServiceId() : m_live->serviceId();
}

void ServiceList::resumeLive()
{
    if (!m_live)
        return;
    // A song item recovered without its song (an older journal) can't render again, so the
    // stored item takes its place, as before #176.
    const std::optional<ServiceItem> &source = m_live->item().source;
    const bool complete = source && (source->kind != ServiceItem::Kind::Song || !source->ref.isNull());
    m_keptLive = complete ? source->id : QUuid();
    letGoOfKeptReading();
    // The journal keeps a reading's song but not what its expansion warned about (a fallback,
    // a cut passage). Expanded again to the same song, those warnings still hold. Expanded to
    // another, it was frozen through a Bibles change before the crash, and stays frozen.
    if (complete && source->kind == ServiceItem::Kind::Scripture && m_scripture) {
        const ScriptureExpansion again = expandScripture(*source, m_songs ? m_songs->templates() : templateSet({}));
        if (again.song == m_live->item().song)
            m_keptWarnings = again.warnings;
        else
            m_frozenReading = source->id;
    }
    const std::optional<LiveItem> keep = keptLive(false);
    const QUuid liveId = runningServiceId();
    if (m_open && m_open->id == liveId) {
        rebuild(keep ? &*keep : nullptr);
        if (m_preflight)
            m_preflight->verifyNew(serviceAssets());
    }
    syncLiveService(keep, false);
    if (!m_open && !m_live->liveServiceId().isNull())
        openService(braceless(m_live->liveServiceId()));
    if (const int index = openLiveIndex(); index >= 0)
        select(index);
}

void ServiceList::dropKeptLive()
{
    m_keptLive = QUuid();
    letGoOfKeptReading();
}

void ServiceList::letGoOfKeptReading()
{
    m_frozenReading = QUuid();
    m_keptWarnings.clear();
}

std::optional<LiveItem> ServiceList::keptLive(bool render, LiveLicense license) const
{
    if (!m_live || m_keptLive.isNull() || m_live->itemId() != m_keptLive)
        return std::nullopt;
    const LiveItem &live = m_live->item();
    // LiveState's live item never takes in m_keptWarnings (reloadService keeps it as it is).
    const auto withKeptWarnings = [this](LiveItem item) {
        for (qsizetype i = m_keptWarnings.size() - 1; i >= 0; --i)
            if (!item.warnings.contains(m_keptWarnings[i]))
                item.warnings.prepend(m_keptWarnings[i]);
        return item;
    };
    if (!render)
        return withKeptWarnings(live);
    // The item as it was when it went live, with its song and template as now.
    const ServiceItem &source = *live.source;
    const TemplateSet templates = m_songs ? m_songs->templates() : templateSet({});
    const bool frozen = live.id() == m_frozenReading;
    if (source.kind == ServiceItem::Kind::Scripture && !frozen)
        return expandReading(source, templates).live;
    // A reading frozen by a Bibles change renders again from the song it went live with:
    // expanded again, it would be in another translation, with other verses under the reader.
    return withKeptWarnings(liveItem(source, frozen ? live.song : songFor(source), templates,
                                     license == LiveLicense::New && m_songs ? m_songs->ccliLicense() : live.ccliLicense));
}

void ServiceList::setSelection(int index)
{
    m_selected = m_open && index >= 0 && index < m_open->items.size() ? index : -1;
    m_shows = ShowSource::Service;
    emit selectionChanged();
}

void ServiceList::showLibrarySong()
{
    show(ShowSource::LibrarySong);
}

void ServiceList::showPassage()
{
    show(ShowSource::Passage);
}

void ServiceList::show(ShowSource source)
{
    if (m_shows == source)
        return;
    m_shows = source;
    emit selectionChanged();
}

void ServiceList::refresh(bool contentChanged, LiveLicense license)
{
    // A new look has the live reading's verses looked up again. If it went live in the fallback because of a
    // lock, they could be in its own translation by now.
    if (contentChanged && m_bibles && m_bibles->readingInstalledSoon())
        freezeLive();
    const std::optional<LiveItem> keep = keptLive(contentChanged, license);
    if (m_open) {
        rebuild(keep ? &*keep : nullptr);
        if (m_preflight)
            m_preflight->verifyNew(serviceAssets());
    }
    if (m_live && (contentChanged || (m_open && m_live->serviceId() == m_open->id)))
        syncLiveService(keep, contentChanged);
}

std::optional<Song> ServiceList::songFor(const ServiceItem &item, QList<DeckSource> *decks) const
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return std::nullopt;
    switch (item.kind) {
    case ServiceItem::Kind::Song:
        return m_songs->loadSong(item.ref);
    case ServiceItem::Kind::Presentation:
        // The item is expanded here, so the journal saves this song and recovery renders it again.
        if (const std::optional<Presentation> deck = PresentationStore(*library).load(item.ref)) {
            if (decks && !deck->sourcePath.isEmpty())
                *decks << DeckSource{item.id, item.ref, item.title, deck->sourcePath, deck->sourceStamp};
            return presentationSong(item, *deck, library->mediaPath());
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

QList<RenderedItem> ServiceList::renderItems(const Service &service, QList<DeckSource> *decks) const
{
    QList<RenderedItem> rendered;
    const TemplateSet templates = m_songs ? m_songs->templates() : templateSet({});
    const QString license = m_songs ? m_songs->ccliLicense() : QString();
    for (const ServiceItem &item : std::as_const(service.items)) {
        if (item.kind == ServiceItem::Kind::Scripture) {
            // Expanded here, so the song is what the journal saves and recovery renders again.
            rendered << expandReading(item, templates);
            continue;
        }
        rendered << RenderedItem{liveItem(item, songFor(item, decks), templates, license), {}};
    }
    return rendered;
}

QList<LiveItem> ServiceList::buildLiveItems(const Service &service, QList<DeckSource> *decks) const
{
    QList<LiveItem> built;
    for (RenderedItem &item : renderItems(service, decks))
        built << std::move(item.live);
    return built;
}

std::optional<ServiceList::RenderedService> ServiceList::renderedService(const QUuid &id) const
{
    const std::optional<Service> service = m_store ? m_store->load(id) : std::nullopt;
    if (!service)
        return std::nullopt;
    return RenderedService{*service, renderItems(*service), m_media};
}

QList<QUuid> ServiceList::serviceAssets() const
{
    return m_open ? preflightAssets(m_liveItems, m_open->defaultBackground) : QList<QUuid>{};
}

bool ServiceList::updateItemProblems()
{
    const MediaChecks checks = m_preflight ? m_preflight->checks() : MediaChecks{};
    QHash<QUuid, ItemPreflight> problems;
    for (const LiveItem &item : std::as_const(m_liveItems))
        problems[item.id()] = itemPreflight(item, checks);
    QHash<QUuid, QString> troubles;
    for (const QUuid &asset : serviceAssets()) {
        if (const QString trouble = mediaTrouble(checks, asset); !trouble.isEmpty())
            troubles.insert(asset, trouble);
    }
    const bool changed = problems != m_problems || troubles != m_troubles;
    m_problems = std::move(problems);
    m_troubles = std::move(troubles);
    return changed;
}

void ServiceList::rebuild(const LiveItem *keep)
{
    QList<DeckSource> decks;
    m_liveItems.clear();
    m_suggestions.clear();
    QHash<QUuid, QStringList> logged;   // only the open items', so the map doesn't grow
    if (m_open) {
        m_liveItems = buildLiveItems(*m_open, &decks);
        keepIn(m_liveItems, keep);
        QList<SongCandidate> candidates;
        bool haveCandidates = false;
        for (int i = 0; i < m_open->items.size(); ++i) {
            const ServiceItem &item = m_open->items[i];
            logged[item.id] = logNewWarnings(item, m_liveItems[i].warnings);
            // What an unlinked imported song may be, for the operator to pick (#55).
            QVariantList suggestions;
            const std::optional<PcoSong> pco = snapshotSong(item.importSnapshot);
            if (item.kind == ServiceItem::Kind::Placeholder && pco && m_songs && m_songs->library()) {
                if (!haveCandidates) {
                    candidates = SongStore(*m_songs->library()).matchCandidates();
                    haveCandidates = true;
                }
                const SongMatch m = matchSong(*pco, candidates);
                QList<QUuid> ids = m.kind == SongMatch::Kind::Linked ? QList<QUuid>{m.songId} : m.candidates;
                for (const QUuid &id : ids) {
                    for (const SongCandidate &c : std::as_const(candidates)) {
                        if (c.id == id)
                            suggestions << QVariantMap{{"id", braceless(c.id)}, {"title", c.title}};
                    }
                }
            }
            m_suggestions << suggestions;
        }
    }
    m_loggedWarnings = logged;
    m_decks->watch(decks);
    updateItemProblems();
    announceService();
    emit selectionChanged();
    // A repair may leave nothing new to verify, so the preflight says nothing; the summary
    // still changed.
    if (const PreflightReport report = preflightReport(); report != m_announcedPreflight) {
        m_announcedPreflight = report;
        emit preflightChanged();
        updateCheckLine();
    }
}

QStringList ServiceList::logNewWarnings(const ServiceItem &item, const QStringList &warnings) const
{
    // Each logged once, not on every refresh.
    for (const QString &w : warnings) {
        if (!m_loggedWarnings.value(item.id).contains(w))
            qCWarning(lcServices).noquote() << QStringLiteral("\"%1\":").arg(item.title) << w;
    }
    return warnings;
}

void ServiceList::followLive()
{
    // When what's live moves to another item (Next past an item's end), the grid follows,
    // so the operator sees the slides that are on screen.
    const QUuid item = m_live->itemId();
    if (item == m_lastLiveItem)
        return;
    const QUuid previous = std::exchange(m_lastLiveItem, item);
    if (!m_keptLive.isNull() && item != m_keptLive) {
        const QUuid kept = m_keptLive;
        dropKeptLive();
        // The stored copy goes live next. It may be a reading in the new translation after a Bibles change,
        // or a song with a license number that was read late.
        takeInStoredCopy(kept);
    }
    const int index = openLiveIndex();
    if (index < 0)
        return;
    if (!m_live->inAutoStep()) {
        setSelection(index);
    } else if (m_selected >= 0 && m_open->items[m_selected].id == previous) {
        // Nobody asked for an automatic step (#377). The selection follows only from the item that was live,
        // and what Show lists stays.
        m_selected = index;
        emit selectionChanged();
    }
}

void ServiceList::takeInStoredCopy(const QUuid &itemId)
{
    // Only that item is rendered again: this runs as the next item goes live, and rendering
    // the whole service holds up its frame (about 30 ms for 20 items in a release build).
    const QUuid serviceId = m_live->serviceId();
    const bool isOpen = m_open && m_open->id == serviceId;
    std::optional<Service> stored;
    qsizetype i = -1;
    LiveItem built;
    if (const Library *library = m_songs ? m_songs->library() : nullptr) {
        const Library::ReadNow now(*library);
        stored = isOpen ? m_open : (m_store ? m_store->load(serviceId) : std::nullopt);
        i = stored ? findItem(stored->items, itemId) : -1;
        if (i >= 0) {
            Service one;
            one.items = {stored->items[i]};
            built = buildLiveItems(one).value(0);
        }
    }
    if (i < 0)
        return;
    QList<LiveItem> items = m_live->serviceItems();
    for (LiveItem &item : items) {
        if (item.id() != itemId)
            continue;
        // Previous still shows the item as it was if, for example, its song can't be loaded now. The row says so.
        if (!built.error.isEmpty() || (built.slides.isEmpty() && !item.slides.isEmpty())) {
            const QString why = !built.error.isEmpty()
                ? built.error : tr("It couldn't be loaded again, so it stays as it was shown.");
            built = item;
            built.warnings << why;
        }
        item = built;
    }
    if (isOpen) {
        m_liveItems[i] = built;
        m_loggedWarnings[itemId] = logNewWarnings(stored->items[i], built.warnings);
        updateItemProblems();
        announceService();
        emit selectionChanged();
        if (m_preflight)
            m_preflight->verifyNew(serviceAssets());   // the stored item may have another background
    }
    // Previous mustn't bring the kept copy back.
    m_live->reloadService(serviceId, items, stored->defaultBackground);
}

void ServiceList::importServices(const QUrl &folder)
{
    if (!m_store)
        return;
    int imported = 0;
    QStringList lines;
    QString last;
    const QFileInfoList files = QDir(folder.toLocalFile())
                                    .entryInfoList({QStringLiteral("*") + kServiceSuffix}, QDir::Files, QDir::Name);
    for (const QFileInfo &file : files) {
        QFile f(file.absoluteFilePath());
        // A service is a few KB; anything far bigger isn't one.
        if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) {
            lines << QStringLiteral("Couldn't read %1: %2").arg(file.fileName(), f.isOpen() ? "too large" : f.errorString());
            continue;
        }
        ServiceJsonResult r = serviceFromJson(f.readAll());
        if (!r.service) {
            lines << QStringLiteral("Couldn't read %1: %2").arg(file.fileName(), r.error);
            continue;
        }
        if (!r.service->id.isNull() && m_store->load(r.service->id)) {
            lines << QStringLiteral("Skipped %1: already in the library.").arg(file.fileName());
            continue;
        }
        if (const ServiceStore::Result saved = m_store->save(*r.service); !saved.ok) {
            lines << (saved.busy ? busyReport(tr("Couldn't save %1").arg(file.fileName()))
                                 : QStringLiteral("%1: %2").arg(file.fileName(), saved.error));
            continue;
        }
        for (const QString &w : std::as_const(r.warnings))
            lines << QStringLiteral("%1: %2").arg(file.fileName(), w);
        ++imported;
        last = braceless(r.service->id);
    }
    lines.prepend(QStringLiteral("Imported %1 services.").arg(imported));
    if (imported > 0)
        emit servicesChanged();
    // The opening warning goes after the summary instead of replacing it.
    QString warning;
    if (!last.isEmpty())
        open(last, &warning);
    if (!warning.isEmpty())
        lines << warning;
    setReport(lines.join('\n'));
}

QString ServiceList::openId() const
{
    return m_open ? braceless(m_open->id) : QString();
}

QString ServiceList::openTitle() const
{
    return m_open ? m_open->title : QString();
}

QString ServiceList::serviceBackgroundId() const
{
    return m_open ? m_open->defaultBackground.toString() : QString();
}

QVariantList ServiceList::items() const
{
    QVariantList list;
    if (!m_open)
        return list;
    for (int i = 0; i < m_open->items.size(); ++i) {
        const ServiceItem &it = m_open->items[i];
        const ItemPreflight problem = m_problems.value(it.id);
        const MissingPart missing = missingPart(it);
        const qint64 length = runningTime(it, m_media).value_or(0);
        const int importedLength = importedSeconds(it);
        const auto advance = overrides::slideAdvance(it.overrides);
        list.append(QVariantMap{{"id", braceless(it.id)}, {"kind", kindName(it.kind)}, {"title", it.title},
                                {"body", it.kind == ServiceItem::Kind::Text ? it.body : QString()},
                                {"songId", it.kind == ServiceItem::Kind::Song ? braceless(it.ref) : QString()},
                                {"arrangementId", it.kind == ServiceItem::Kind::Song ? braceless(it.arrangement) : QString()},
                                {"hasCustomSequence", it.kind == ServiceItem::Kind::Song && !it.customSequence.isEmpty()},
                                {"hasSlides", !m_liveItems.value(i).slides.isEmpty()},
                                {"warnings", m_liveItems.value(i).warnings.join('\n')},
                                {"mediaWarnings", problem.problems.join('\n')},
                                {"missing", problem.missing},
                                {"canRelink", problem.canRelink},
                                {"canTakeMedia", canTakeMedia(it)}, {"canClearMedia", canClearMedia(it)},
                                {"mediaId", it.kind == ServiceItem::Kind::Media ? braceless(it.ref) : QString()},
                                {"needsFile", missing == MissingPart::File},
                                {"songPlaceholder", missing == MissingPart::Song}, {"suggestions", m_suggestions.value(i)},
                                {"pcoRemoved", it.pcoRemoved},
                                {"templateId", braceless(overrideTemplateId(it.overrides))},
                                {"templateKind", templateKindName(templateKindFor(it.kind))},
                                {"usesLowerThird", m_liveItems.value(i).tmpl.kind == TemplateKind::LowerThird},
                                {"lowerThirdRoute", [&] {
                                     const auto r = overrides::lowerThirdRoute(it.overrides);
                                     return r ? lowerThirdRouteName(*r) : QString();
                                 }()},
                                {"templateLowerThirdRoute", lowerThirdRouteName(m_liveItems.value(i).tmpl.lowerThirdRoute)},
                                {"plannedSeconds", plannedSeconds(it)},
                                {"ownPlannedSeconds", overrides::ownPlannedSeconds(it.overrides).value_or(0)},
                                {"importedLength", importedLength > 0 ? durationText(importedLength * 1000LL) : QString()},
                                {"advanceSeconds", advance ? advance->seconds : 0},
                                {"advanceThen", advanceThenName(advance ? advance->then : SlideAdvance::Then::Stay)},
                                {"advanceText", advance ? advanceText(*advance, hasOwnTimes(m_liveItems.value(i))) : QString()},
                                {"referenceTemplateId", it.kind == ServiceItem::Kind::Scripture
                                                            ? braceless(itempassage::referenceTemplate(it.passage))
                                                            : QString()},
                                {"backgroundId", overrideBackground(it.overrides).toString()},
                                {"canHaveBackground", canHaveBackground(it)},
                                {"duration", length > 0 ? durationText(length) : QString()},
                                {"canReimport", m_decks->source(it.id).has_value()},
                                {"deckWarning", m_decks->state(it.id) == DeckState::Changed
                                                    ? tr("The deck changed since it was imported. Re-import it from "
                                                         "the item's menu.")
                                                    : QString()},
                                {"color", it.color}});
    }
    return list;
}

QString ServiceList::totals() const
{
    return m_open ? serviceTotals(m_open->items, m_media) : QString();
}

QString ServiceList::selectedTitle() const
{
    return m_open && m_selected >= 0 && m_selected < m_open->items.size() ? m_open->items[m_selected].title
                                                                           : QString();
}

QString ServiceList::selectedSongId() const
{
    if (!m_open || m_selected < 0 || m_selected >= m_open->items.size())
        return {};
    const ServiceItem &it = m_open->items[m_selected];
    return it.kind == ServiceItem::Kind::Song ? braceless(it.ref) : QString();
}

QString ServiceList::selectedReadingId() const
{
    if (!inGrid() || !m_open || m_selected < 0 || m_selected >= m_open->items.size())
        return {};
    const ServiceItem &it = m_open->items[m_selected];
    return it.kind == ServiceItem::Kind::Scripture ? braceless(it.id) : QString();
}

QVariantList ServiceList::selectedSlides() const
{
    return slidesFor(m_selected);
}

QVariantList ServiceList::slidesFor(int index) const
{
    if (index < 0 || index >= m_liveItems.size())
        return {};
    const LiveItem &item = m_liveItems[index];
    const bool song = item.source && item.source->kind == ServiceItem::Kind::Song;
    const QList<LiveSlide> shown = shownSlides(item);
    QVariantList slides = slideMaps(shown, /*songGroups=*/song);
    const qint64 length = item.source ? runningTime(*item.source, m_media).value_or(0) : 0;
    for (qsizetype i = 0; i < slides.size(); ++i) {
        const LiveSlide &slide = shown[i];
        const bool media = isMediaSlide(slide);
        const BackgroundRef background = tileBackground(slide);
        const QUuid asset = background.mediaAsset();
        auto drawnAsset = m_drawnAssets.constFind(asset);
        if (drawnAsset == m_drawnAssets.constEnd()) {
            QVariantMap fields;
            if (const auto known = m_media.assets.constFind(asset); known != m_media.assets.constEnd()) {
                const QString path = thumbnailPath(m_media, asset);
                fields = {{"thumbnail", path.isEmpty() ? QUrl() : QUrl::fromLocalFile(path)},
                          {"scaling", scalingName(known->scaling)},
                          {"kind", kindName(known->kind)}};
            }
            drawnAsset = m_drawnAssets.insert(asset, fields);
        }
        QVariantMap map = slides[i].toMap();
        map.insert("media", media);
        map.insert(songSlideFields(item, slide, song ? item.source->ref : QUuid()));
        const QString key = itemSlideKey(slide);
        const int own = item.source ? overrides::ownSlideSeconds(item.source->overrides, key).value_or(0) : 0;
        map.insert("itemSlideKey", key);
        map.insert("ownSeconds", own);
        map.insert("ownTime", own > 0 ? durationText(own * 1000LL) : QString());
        map.insert("macro", item.source ? toVariantMap(overrides::slideMacro(item.source->overrides, key)) : QVariantMap());
        map.insert("background", QVariantMap{
                                     {"id", braceless(asset)},
                                     {"color", background.color()},   // #399
                                     {"asset", *drawnAsset},
                                     {"trouble", m_troubles.value(asset)},
                                     {"kind", media ? drawnAsset->value("kind").toString() : QString()},
                                     {"duration", media && length > 0 ? durationText(length) : QString()},
                                 });
        slides[i] = map;
    }
    return slides;
}

// After serviceChanged's listeners have the new items: another service opened, or an item
// went, may change which are collapsed.
void ServiceList::announceService()
{
    if (m_open)
        forgetRemovedReadings(*m_open);
    else
        updateUnsavedReferences();
    emit serviceChanged();
    if (const QStringList ids = collapsed(); ids != m_collapsedShown) {
        m_collapsedShown = ids;
        emit collapsedChanged();
    }
}

void ServiceList::setCollapsed(const QString &itemId, bool collapsed)
{
    const QUuid id = QUuid::fromString(itemId);
    if (!m_open || id.isNull() || findItem(m_open->items, id) < 0 || m_collapsed.contains(id) == collapsed)
        return;
    if (collapsed)
        m_collapsed.insert(id);
    else
        m_collapsed.remove(id);
    m_collapsedShown = this->collapsed();
    emit collapsedChanged();
}

// In service order.
QStringList ServiceList::collapsed() const
{
    QStringList ids;
    if (m_open) {
        for (const ServiceItem &item : std::as_const(m_open->items)) {
            if (m_collapsed.contains(item.id))
                ids << braceless(item.id);
        }
    }
    return ids;
}

bool ServiceList::runPreflight(const QString &serviceId)
{
    const QUuid id = QUuid::fromString(serviceId);
    if (isOpenService(id)) {
        // Its banner is hidden on the Services page, where the row's menu is, so the report
        // line says what was found too.
        if (m_missingSearch)
            m_missingSearch->retryFailed();   // the operator may have fixed what made a copy fail
        if (m_preflight) {
            if (m_otherCheck)
                m_otherCheck->cancel();   // the newer request has the line
            m_reportedCheck = id;
            setReport(ServiceMediaCheck::checkingLine(m_open->title), {}, /*inProgress=*/true);
            m_reportIsFromJob = true;
        }
        startPreflight();
        return true;
    }
    const std::optional<Service> s = m_store ? m_store->load(id) : std::nullopt;
    if (!s) {
        setReport(tr("Nothing was checked: the service is gone from the library."));
        return false;
    }
    if (!m_otherCheck)
        return false;
    m_reportedCheck = QUuid();   // the newer request has the line; the open one's banner still shows
    m_otherCheck->check(*s, buildLiveItems(*s));
    return true;
}

void ServiceList::clearReport()
{
    if (!m_reportInProgress)
        setReport({});
}

void ServiceList::dropProgressReport()
{
    if (m_reportInProgress)
        setReport({});
}

void ServiceList::dropReportedCheck()
{
    dropProgressReport();
    m_reportedCheck = QUuid();
}

void ServiceList::startPreflight()
{
    if (m_preflight)
        m_preflight->verify(serviceAssets());
}

void ServiceList::setDeckCheckInterval(int ms)
{
    m_decks->setInterval(ms);
}

void ServiceList::setMediaDecode(MediaDecode decode)
{
    if (m_otherCheck)
        m_otherCheck->setDecode(decode);
    if (m_preflight)
        m_preflight->setDecode(std::move(decode));
}

void ServiceList::setNeedsDownload(const NeedsDownload &needsDownload)
{
    if (m_otherCheck)
        m_otherCheck->setNeedsDownload(needsDownload);
    if (m_preflight)
        m_preflight->setNeedsDownload(needsDownload);
}

bool ServiceList::preflightChecking() const
{
    return (m_preflight && m_preflight->checking()) || (m_recheck && m_recheck->isActive());
}

PreflightReport ServiceList::preflightReport() const
{
    return m_open ? visualis::preflightReport(m_liveItems, m_open->defaultBackground,
                                              m_preflight ? m_preflight->checks() : MediaChecks{})
                  : PreflightReport{};
}

void ServiceList::updateCheckLine()
{
    if (m_shownCheck.isNull() || !isOpenService(m_shownCheck) || preflightChecking())
        return;
    // A file that was just linked has no result yet. The line updates when its check ends.
    const MediaChecks checks = m_preflight ? m_preflight->checks() : MediaChecks{};
    if (!std::ranges::all_of(serviceAssets(), [&](const QUuid &asset) { return checks.contains(asset); }))
        return;
    const QString line = ServiceMediaCheck::resultLine(m_open->title, m_announcedPreflight.text());
    if (line == m_report)
        return;
    const QUuid service = m_shownCheck;
    reportFromJob(line);
    m_shownCheck = service;
}

std::optional<ServiceCheck> ServiceList::serviceCheck() const
{
    if (!m_open)
        return std::nullopt;
    ServiceCheck check{.mediaChecking = preflightChecking(),
                       .media = preflightReport(),
                       .decksStalled = m_decks->stalled(),
                       .decksLastLooked = m_decks->lastLooked(),
                       .plan = {.imported = openImported(), .lastImportedAt = m_open->lastImportedAt}};
    for (qsizetype i = 0; i < m_open->items.size(); ++i) {
        const ServiceItem &item = m_open->items[i];
        const LiveItem live = m_liveItems.value(i);
        // An item removed in Planning Center stays in the service, but nobody needs its song, lyrics or file.
        if (!item.pcoRemoved) {
            const MissingPart missing = missingPart(item);
            // The media summary already counts an item with `notInLibrary`. The live item's own copy can have
            // `notInLibrary` too, because the copy is kept after its song is deleted.
            if (missing == MissingPart::Song && !live.notInLibrary)
                check.songsNotInLibrary << item.title;
            else if (missing == MissingPart::File)
                check.mediaWithoutFile << item.title;
            // The live item's copy is still a song after the stored item stops being one, so this checks both.
            else if (item.kind == ServiceItem::Kind::Song && hasNoLyrics(live))
                check.songsWithoutLyrics << item.title;
        }
        if (item.kind == ServiceItem::Kind::Scripture) {
            check.readings.append({item.title, !live.slides.isEmpty(), live.warnings});
        } else if (item.kind == ServiceItem::Kind::Presentation) {
            const std::optional<DeckSource> source = m_decks->source(item.id);
            check.decks.append({.title = item.title,
                                .state = source ? std::optional(m_decks->state(item.id)) : std::nullopt,
                                .stamped = !source || !source->imported.isNull()});
        }
    }
    return check;
}

void ServiceList::setReport(const QString &report, const QString &details, bool inProgress)
{
    if (!report.isEmpty())
        qCInfo(lcServices).noquote() << report;
    m_report = report;
    m_reportDetails = details;
    m_reportInProgress = inProgress;
    // The line belongs to this message now. A check or a search that writes it sets these again.
    m_shownCheck = QUuid();
    m_reportIsFromJob = false;
    emit reportChanged();
}

bool ServiceList::reportFromJob(const QString &report, const QString &details)
{
    if (!m_report.isEmpty() && !m_reportIsFromJob && !m_reportInProgress) {
        qCInfo(lcServices).noquote() << report;
        return false;
    }
    setReport(report, details);
    m_reportIsFromJob = true;
    return true;
}

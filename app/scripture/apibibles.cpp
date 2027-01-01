#include "scripture/apibibles.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "scripture/passagelookup.h"
#include "service/servicestore.h"

#include <QLoggingCategory>
#include <QQmlEngine>

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <span>
#include <utility>

using namespace visualis;
using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(lcApiBibles, "visualis.bible.fetch")

namespace {

constexpr int kDaysAhead = 14;
constexpr auto kLookMs = 200ms;
constexpr auto kBusyLookMs = 2000ms;   // while another program has the library locked
// The waits after each error in a row, as multiples of the first one, which is 30 s.
constexpr std::array kOfflineWaits{1, 2, 4, 8, 16, 20};   // up to 10 min, since trying costs no request
constexpr std::array kBusyWaits{1, 4, 20, 360};   // up to 3 h. At first, it may only be too many requests at once.
constexpr int kLongestRetry = 360;   // 3 h. The key has 5,000 requests a month.

QList<ChapterId> chaptersOf(const ApiText &text, const QList<VerseRange> &ranges)
{
    QList<ChapterId> out;
    for (const auto &[book, chapter] : chaptersIn(ranges))
        out << ChapterId{text.bibleId, book, chapter};
    return out;
}

} // namespace

ApiBibles::ApiBibles(SongLibrary *songs, BibleLibrary *bibles, ServiceList *services, BibleKeys::StoreFor keys, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_bibles(bibles)
    , m_services(services)
    , m_keys(keys(QString::fromLatin1(BibleKeys::kApiBible)))
{
    m_wait.setSingleShot(true);
    m_wait.callOnTimeout(this, [this] {
        ++m_waited;
        fetchNext();
    });
    m_retry.setSingleShot(true);
    m_retry.callOnTimeout(this, &ApiBibles::fetchNext);
    m_look.setSingleShot(true);
    m_look.setInterval(kLookMs);
    m_look.callOnTimeout(this, &ApiBibles::lookForNeeds);
    m_publish.setSingleShot(true);
    m_publish.setInterval(500ms);
    m_publish.callOnTimeout(this, &ApiBibles::publish);
    m_hourly.callOnTimeout(this, [this] {
        if (m_store.deleteOld())
            publish();
        lookForNeeds();
    });
    m_hourly.start(1h);
    connect(&m_store, &ApiBibleStore::opened, this, [this] {
        // The chapter may have arrived since it was requested.
        forget([this](const ChapterId &id) { return !needed(id) && !m_refreshing.contains(id); });
        publish();
        fetchNext();
        lookForNeeds();
    });

    connect(m_songs, &SongLibrary::libraryClosing, this, &ApiBibles::closeLibrary);
    connect(m_songs, &SongLibrary::libraryChanged, this, &ApiBibles::openLibrary);
    // BibleLibrary also sends this signal when it gets text from this class. The check then finds nothing to fetch.
    connect(m_bibles, &BibleLibrary::changed, &m_look, qOverload<>(&QTimer::start));
    connect(m_bibles, &BibleLibrary::changed, this, &ApiBibles::changed);   // available
    if (m_services) {
        connect(m_services, &ServiceList::servicesChanged, &m_look, qOverload<>(&QTimer::start));
        connect(m_services, &ServiceList::serviceChanged, &m_look, qOverload<>(&QTimer::start));
        connect(m_services, &ServiceList::storedServiceChanged, &m_look, qOverload<>(&QTimer::start));
    }
    openLibrary();
}

ApiBibles::~ApiBibles() = default;

ApiBibles *ApiBibles::create(QQmlEngine *qml, QJSEngine *)
{
    auto *api = new ApiBibles(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                              qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary"),
                              qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"), BibleKeys::keychainStores());
    auto *keys = qml->singletonInstance<BibleKeys *>("Visualis.Ui", "BibleKeys");
    const auto isMine = [](const QString &provider) { return provider == QLatin1String(BibleKeys::kApiBible); };
    connect(keys, &BibleKeys::keySaved, api, [api, isMine](const QString &provider, bool ok) {
        if (ok && isMine(provider))
            api->keyChanged(false);
    });
    connect(keys, &BibleKeys::keyRemoved, api, [api, isMine](const QString &provider) {
        if (isMine(provider))
            api->keyChanged(true);
    });
    return api;
}

void ApiBibles::closeLibrary()
{
    m_client.reset();   // ends the request in flight
    m_inFlight.reset();
    m_queue.clear();
    m_unusable.clear();
    m_refreshing.clear();
    m_refreshed = 0;
    m_retries.clear();
    endWait();
    m_store.close();
    publish();
}

// Nothing is fetched until the library's text has been read from its file. Otherwise it would be fetched twice.
void ApiBibles::openLibrary()
{
    closeLibrary();
    if (const Library *library = m_songs ? m_songs->library() : nullptr)
        m_store.open(apiBiblesPath(library->folder()));
}

bool ApiBibles::needed(const ChapterId &id) const
{
    const auto it = m_store.chapters().constFind(id);
    return it == m_store.chapters().cend() || textAge(it->fetchedAt, QDateTime::currentDateTimeUtc()) != TextAge::Fresh;
}

void ApiBibles::forEachShown(const QList<ServiceItem> &items,
                             const std::function<void(const QString &abbrev, const QString &reference)> &visit) const
{
    for (const ServiceItem &item : items) {
        if (item.kind != ServiceItem::Kind::Scripture)
            continue;
        for (const QStringList &tried : readingTranslations(item.passage, m_bibles->defaultTranslation(), {}))
            if (!tried.isEmpty() && !itempassage::showsPasted(item.passage, tried.first()))
                visit(tried.first(), readingReference(item));
    }
}

QList<ChapterId> ApiBibles::chaptersOf(const QList<ServiceItem> &items) const
{
    QList<ChapterId> out;
    forEachShown(items, [&](const QString &abbrev, const QString &reference) { out << chaptersOf(abbrev, reference); });
    return out;
}

QList<ChapterId> ApiBibles::chaptersOf(const QString &abbrev, const QString &reference) const
{
    const ApiText *text = findApiText(m_bibles->texts().api, abbrev);
    return text ? ::chaptersOf(*text, parseReference(reference).ranges) : QList<ChapterId>();
}

// This runs on the GUI thread after each change, so it never waits for another program's lock.
void ApiBibles::lookForNeeds()
{
    m_look.setInterval(kLookMs);   // after a wait for a lock
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library || !m_store.isOpen() || !m_stopped.isEmpty() || !m_bibles || m_bibles->texts().api.isEmpty())
        return;
    QList<ChapterId> ids;
    if (const Service *open = m_services ? m_services->openService() : nullptr)
        ids = chaptersOf(open->items);
    const QDate today = QDate::currentDate();
    const std::optional<QList<ServiceItem>> coming = [&] {
        const Library::ReadNow now(*library);
        return ServiceStore(*library).readings(today, today.addDays(kDaysAhead));
    }();
    if (coming)
        ids << chaptersOf(*coming);
    else
        m_look.start(kBusyLookMs);
    for (const PassageLookup::Saved &lookup : PassageLookup::saved())
        ids << chaptersOf(lookup.translation.isEmpty() ? m_bibles->defaultTranslation() : lookup.translation, lookup.query);
    ids.removeIf([this](const ChapterId &id) { return !needed(id); });
    enqueue(ids);
}

void ApiBibles::want(const QString &abbrev, const QList<VerseRange> &ranges)
{
    const ApiText *text = m_bibles ? findApiText(m_bibles->texts().api, abbrev) : nullptr;
    if (!text)
        return;
    QList<ChapterId> ids = ::chaptersOf(*text, ranges);
    ids.removeIf([this](const ChapterId &id) { return !needed(id); });
    for (const ChapterId &id : std::as_const(ids))
        m_retries.remove(id);
    if (!ids.isEmpty())
        m_wait.stop();
    enqueue(ids, true);
}

ApiBibles::Outlook ApiBibles::outlook(const QString &abbrev, const QList<VerseRange> &ranges) const
{
    const ApiText *text = m_bibles ? findApiText(m_bibles->texts().api, abbrev) : nullptr;
    Outlook out;
    if (!text)
        return out;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (const ChapterId &id : ::chaptersOf(*text, ranges)) {
        const auto it = m_store.chapters().constFind(id);
        if (it != m_store.chapters().cend() && textAge(it->fetchedAt, now) != TextAge::Expired)
            continue;
        const QString never = !m_stopped.isEmpty() ? m_stopped
                              : m_notAllowed.contains(id.bibleId) ? m_notAllowed.value(id.bibleId)
                                                                  : m_unusable.value(id);
        Outlook one{Outlook::NotAsked, {}};
        if (!never.isEmpty())
            one = {Outlook::Never, never};
        else if (m_wait.isActive())
            one = {Outlook::Later, m_waitsAfter};
        else if (waits(id))
            one = {Outlook::Later, m_retries.value(id).why};
        else if (m_inFlight == id || m_queue.contains(id))
            one.kind = Outlook::OnTheWay;
        if (one.kind > out.kind)   // the chapter that is worst off
            out = one;
    }
    return out;
}

ApiBibles::Outlook ApiBibles::outlook(const QList<ServiceItem> &items) const
{
    Outlook out;
    forEachShown(items, [&](const QString &abbrev, const QString &reference) {
        if (const Outlook one = outlook(abbrev, parseReference(reference).ranges); one.kind > out.kind)
            out = one;
    });
    return out;
}

bool ApiBibles::available() const
{
    return m_bibles && !m_bibles->texts().api.isEmpty();
}

void ApiBibles::refreshService(const QString &serviceId)
{
    tryAgain();
    const Library *library = m_songs ? m_songs->library() : nullptr;
    const Service *open = m_services ? m_services->openService() : nullptr;
    const QUuid id = QUuid::fromString(serviceId);
    std::optional<Service> stored;
    if (library && !(open && open->id == id)) {
        const Library::ReadNow now(*library);
        stored = ServiceStore(*m_songs->library()).load(id);
        if (!stored) {
            if (m_services)
                m_services->reportScripture(tr("The service couldn't be read. Try again in a moment."));
            return;
        }
        open = &*stored;
    }
    const QList<ChapterId> ids = open ? chaptersOf(open->items) : QList<ChapterId>();
    m_refreshing = QSet<ChapterId>(ids.cbegin(), ids.cend());
    m_refreshed = 0;
    if (ids.isEmpty() && m_services)
        m_services->reportScripture(tr("No reading in this service gets its text from API.Bible."));
    enqueue(ids);
}

void ApiBibles::reportRefresh(const QString &report)
{
    m_refreshing.clear();
    m_refreshed = 0;
    if (m_services)
        m_services->reportScripture(report);
}

void ApiBibles::refreshFailed(const QString &why)
{
    reportRefresh(tr("The scripture wasn't refreshed. %1").arg(why));
}

void ApiBibles::tryAgain()
{
    m_stopped.clear();
    m_retries.clear();
    m_notAllowed.clear();
    m_unusable.clear();
    endWait();
    emit changed();
}

QString ApiBibles::problem() const
{
    return !available()              ? QString()
           : !m_stopped.isEmpty()    ? m_stopped
           : !m_waitsAfter.isEmpty() ? m_waitsAfter
           : !m_retries.isEmpty()    ? m_retries.cbegin()->why
           : !m_notAllowed.isEmpty() ? *m_notAllowed.cbegin()
           : !m_unusable.isEmpty()   ? *m_unusable.cbegin()
                                     : QString();
}

void ApiBibles::enqueue(const QList<ChapterId> &ids, bool first)
{
    // While every chapter waits, one that wasn't needed before goes first and is tried at once. The wait may have
    // grown to hours since Friday, and the service may be today.
    const bool waiting = m_wait.isActive();
    qsizetype at = first || waiting ? 0 : m_queue.size();
    for (const ChapterId &id : ids) {
        if (!m_stopped.isEmpty() || m_inFlight == id || m_unusable.contains(id) || m_notAllowed.contains(id.bibleId))
            continue;
        if (const qsizetype was = m_queue.indexOf(id); was >= 0) {
            if (!first || was < at)
                continue;
            m_queue.removeAt(was);
        } else if (waiting) {
            m_wait.stop();
        } else if (m_inFlight) {
            m_added << id;
        }
        m_queue.insert(at++, id);
    }
    fetchNext();
    emit changed();
}

void ApiBibles::forget(const std::function<bool(const ChapterId &)> &which)
{
    m_queue.removeIf(which);
    m_retries.removeIf([&which](const auto &it) { return which(it.key()); });
    if (m_inFlight && which(*m_inFlight)) {
        m_client.reset();
        m_inFlight.reset();
    }
    if (m_queue.isEmpty() && !m_inFlight)
        endWait();
}

bool ApiBibles::waits(const ChapterId &id) const
{
    const auto it = m_retries.constFind(id);
    return it != m_retries.cend() && !it->until.hasExpired();
}

void ApiBibles::waitWithAll(ApiBibleError::Kind kind, const QString &why)
{
    if (std::exchange(m_waitKind, kind) != kind)
        m_waited = 0;
    m_waitsAfter = why;
    const std::span<const int> waits = kind == ApiBibleError::Busy ? std::span<const int>(kBusyWaits) : kOfflineWaits;
    m_wait.start(m_firstWaitMs * waits[qMin(size_t(m_waited), waits.size() - 1)]);
}

void ApiBibles::endWait()
{
    m_wait.stop();
    m_waitKind = ApiBibleError::None;
    m_waited = 0;
    m_waitsAfter.clear();
}

void ApiBibles::fetchNext()
{
    if (!m_store.isOpen() || m_inFlight || m_queue.isEmpty() || m_wait.isActive() || !m_stopped.isEmpty())
        return;
    const auto next = std::ranges::find_if(m_queue, [this](const ChapterId &id) { return !waits(id); });
    if (next == m_queue.end()) {
        qint64 ms = std::numeric_limits<int>::max();
        for (const ChapterId &id : std::as_const(m_queue))
            ms = qMin(ms, m_retries.value(id).until.remainingTime());
        m_retry.start(int(ms));
        return;
    }
    if (!m_key) {
        if (std::exchange(m_fetchWaitsForKey, true))
            return;
        withKey(this, [this](const QByteArray &key, const QString &why) {
            m_fetchWaitsForKey = false;
            if (key.isEmpty())
                stop(why);
            else
                fetchNext();
        });
        return;
    }
    if (!m_client)
        m_client = std::make_unique<ApiBibleClient>(&m_network, m_baseUrl, *m_key);
    const ChapterId id = m_queue.takeAt(next - m_queue.begin());
    m_inFlight = id;
    m_added.clear();
    // Opening another library or changing the key destroys the client, and then this callback never runs.
    m_client->chapter(id.bibleId, id.book, id.chapter, [this, id](const ApiBibleChapter &chapter, const ApiBibleError &error) {
        m_inFlight.reset();
        answered(id, chapter, error);
        fetchNext();
        emit changed();
    });
}

void ApiBibles::listBibles(QObject *context, ApiBibleClient::Done<ApiBibleList> done)
{
    m_listClient.reset();
    withKey(context, [this, listing = ++m_listing, context = QPointer(context), done = std::move(done)](const QByteArray &key, const QString &why) {
        if (listing != m_listing)
            return;
        if (key.isEmpty())
            return done({}, {ApiBibleError::BadKey, 0, why});
        m_listClient = std::make_unique<ApiBibleClient>(&m_network, m_baseUrl, key);
        m_listClient->bibles([context, done](const ApiBibleList &list, const ApiBibleError &error) {
            if (context)
                done(list, error);
        });
    });
}

void ApiBibles::withKey(QObject *context, KeyDone done)
{
    if (m_key)
        return done(*m_key, {});
    m_keyWaiters << KeyWaiter{context, std::move(done)};
    if (m_keyWaiters.size() == 1)
        readKey();
}

void ApiBibles::readKey()
{
    struct Loaded {
        std::optional<QByteArray> key;
        QString error;
    };
    m_keychain.read([store = m_keys] {
        Loaded l;
        l.key = store->loadSecret(&l.error);
        return l;
    }, [this, use = m_keyUse](const Loaded &l) {
        if (use != m_keyUse)   // it was replaced meanwhile
            return readKey();
        m_key = l.key;
        const QString why = l.key ? QString() : !l.error.isEmpty() ? l.error
            : tr("No API.Bible key is saved on this Mac. Add it in Settings > Bibles.");
        for (const KeyWaiter &waiter : std::exchange(m_keyWaiters, {}))
            if (waiter.context)
                waiter.done(l.key.value_or(QByteArray()), why);
    });
}

void ApiBibles::answered(const ChapterId &id, const ApiBibleChapter &chapter, const ApiBibleError &error)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QString why = error.message;
    bool refreshing = m_refreshing.contains(id);
    if (error.kind != ApiBibleError::Busy && error.kind != ApiBibleError::Offline)
        endWait();   // API.Bible takes this key's requests
    if (error.kind != ApiBibleError::Server)
        m_retries.remove(id);
    switch (error.kind) {
    case ApiBibleError::None:
    case ApiBibleError::NotFound:
        return keep(id, {now, error.kind == ApiBibleError::NotFound, chapter.verses});
    case ApiBibleError::BadKey:
        return stop(tr("%1 Check it in Settings > Bibles.").arg(error.message));
    case ApiBibleError::NotAllowed: {
        QString abbrev;
        for (const ApiText &text : m_bibles->texts().api)
            if (text.bibleId == id.bibleId)
                abbrev = text.abbrev;
        why = tr("The API.Bible key can't be used for %1. Check the key's Bibles on api.bible.").arg(abbrev);
        m_notAllowed.insert(id.bibleId, why);
        forget([&id](const ChapterId &other) { return other.bibleId == id.bibleId; });
        refreshing = std::ranges::any_of(m_refreshing, [&id](const ChapterId &other) { return other.bibleId == id.bibleId; });
        break;
    }
    case ApiBibleError::Unusable:
        m_unusable.insert(id, why);
        break;
    case ApiBibleError::Busy:
    case ApiBibleError::Offline: {
        m_queue << id;
        waitWithAll(error.kind, why);
        // Queue what was added meanwhile again, now that every chapter waits, so that it's tried at once too.
        QList<ChapterId> added = std::exchange(m_added, {});
        added.removeIf([this](const ChapterId &other) { return !m_queue.removeOne(other); });
        enqueue(added);
        break;
    }
    case ApiBibleError::Server: {
        m_queue << id;
        Retry &retry = m_retries[id];
        retry.why = why;
        retry.waitMs = retry.waitMs == 0 ? m_firstWaitMs : qMin(retry.waitMs * 2, m_firstWaitMs * kLongestRetry);
        retry.until.setRemainingTime(retry.waitMs);
        break;
    }
    }
    if (refreshing)
        refreshFailed(why);
}

void ApiBibles::stop(const QString &why)
{
    m_stopped = why;
    m_queue.clear();
    m_client.reset();
    if (!m_refreshing.isEmpty())
        refreshFailed(why);
    emit changed();
}

void ApiBibles::keep(const ChapterId &id, const FetchedChapter &chapter)
{
    m_store.keep(id, chapter);
    if (m_refreshing.remove(id)) {
        ++m_refreshed;
        if (m_refreshing.isEmpty())
            reportRefresh(m_refreshed == 1 ? tr("Refreshed 1 chapter from API.Bible.")
                                           : tr("Refreshed %1 chapters from API.Bible.").arg(m_refreshed));
    }
    if (m_queue.isEmpty())
        publish();
    else if (!m_publish.isActive())
        m_publish.start();
}

void ApiBibles::publish()
{
    m_publish.stop();
    if (m_bibles)
        m_bibles->setFetched(m_store.chapters().isEmpty() ? nullptr : std::make_shared<const FetchedChapters>(m_store.chapters()));
}

void ApiBibles::keyChanged(bool removed)
{
    ++m_keyUse;
    m_key.reset();
    m_client.reset();
    if (m_inFlight)
        m_queue.prepend(*std::exchange(m_inFlight, std::nullopt));
    tryAgain();
    if (removed) {
        m_queue.clear();
        m_refreshing.clear();
        m_store.removeAll();
        return publish();
    }
    fetchNext();
    lookForNeeds();
}

void ApiBibles::removeBible(const QString &bibleId)
{
    const auto isOfIt = [&bibleId](const ChapterId &id) { return id.bibleId == bibleId; };
    forget(isOfIt);
    m_refreshing.removeIf(isOfIt);
    m_notAllowed.remove(bibleId);
    m_unusable.removeIf([&isOfIt](const auto &it) { return isOfIt(it.key()); });
    m_store.remove(bibleId);
    publish();
    fetchNext();
    emit changed();
}

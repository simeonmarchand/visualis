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
#include <chrono>
#include <utility>

using namespace visualis;
using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(lcApiBibles, "visualis.bible.fetch")

namespace {

constexpr int kDaysAhead = 14;
constexpr auto kLookMs = 200ms;
constexpr auto kBusyLookMs = 2000ms;   // while another program has the library locked
constexpr int kLongestOfflineMs = 10 * 60'000;      // trying costs no request then
constexpr int kLongestWaitMs = 3 * 60 * 60'000;    // the key has 5,000 requests a month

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
    m_wait.callOnTimeout(this, &ApiBibles::fetchNext);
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
        m_queue.removeIf([this](const ChapterId &id) { return !needed(id) && !m_refreshing.contains(id); });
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
    m_wait.stop();
    m_waitMs = m_firstWaitMs;
    m_waitsAfter.clear();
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
    m_waitsAfter.clear();
    m_notAllowed.clear();
    m_unusable.clear();
    m_wait.stop();
    m_waitMs = m_firstWaitMs;
    m_wasBusy = false;
    emit changed();
}

QString ApiBibles::problem() const
{
    return !m_stopped.isEmpty()      ? m_stopped
           : !m_waitsAfter.isEmpty() ? m_waitsAfter
           : !m_notAllowed.isEmpty() ? *m_notAllowed.cbegin()
           : !m_unusable.isEmpty()   ? *m_unusable.cbegin()
                                     : QString();
}

void ApiBibles::enqueue(const QList<ChapterId> &ids, bool first)
{
    qsizetype at = first ? 0 : m_queue.size();
    for (const ChapterId &id : ids) {
        if (!m_stopped.isEmpty() || m_inFlight == id || m_unusable.contains(id) || m_notAllowed.contains(id.bibleId))
            continue;
        if (const qsizetype was = m_queue.indexOf(id); was >= 0) {
            if (!first || was < at)
                continue;
            m_queue.removeAt(was);
        }
        m_queue.insert(at++, id);
    }
    fetchNext();
    emit changed();
}

void ApiBibles::fetchNext()
{
    if (!m_store.isOpen() || m_inFlight || m_queue.isEmpty() || m_wait.isActive() || !m_stopped.isEmpty())
        return;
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
    const ChapterId id = m_queue.takeFirst();
    m_inFlight = id;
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
    switch (error.kind) {
    case ApiBibleError::None:
    case ApiBibleError::NotFound:
        m_waitsAfter.clear();
        m_waitMs = m_firstWaitMs;
        m_wasBusy = false;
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
        m_queue.removeIf([&id](const ChapterId &other) { return other.bibleId == id.bibleId; });
        refreshing = std::ranges::any_of(m_refreshing, [&id](const ChapterId &other) { return other.bibleId == id.bibleId; });
        break;
    }
    case ApiBibleError::Unusable:
        m_unusable.insert(id, why);
        break;
    case ApiBibleError::Busy:
    case ApiBibleError::Offline:
    case ApiBibleError::Server: {
        m_queue << id;   // after the others, in case only this one fails
        m_waitsAfter = why;
        // The first Busy may only be about too many requests at once. After a second one, the month's are used up.
        const bool usedUp = error.kind == ApiBibleError::Busy && std::exchange(m_wasBusy, true);
        const int longest = error.kind == ApiBibleError::Offline ? kLongestOfflineMs : kLongestWaitMs;
        m_wait.start(usedUp ? kLongestWaitMs : qMin(m_waitMs, longest));
        m_waitMs = qMin(m_waitMs * 2, longest);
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
    m_queue.removeIf(isOfIt);
    m_refreshing.removeIf(isOfIt);
    m_notAllowed.remove(bibleId);
    m_unusable.removeIf([&isOfIt](const auto &it) { return isOfIt(it.key()); });
    if (m_inFlight && isOfIt(*m_inFlight)) {
        m_client.reset();
        m_inFlight.reset();
    }
    m_store.remove(bibleId);
    publish();
    fetchNext();
}

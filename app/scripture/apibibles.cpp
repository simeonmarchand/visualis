#include "scripture/apibibles.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "service/servicestore.h"

#include <QFuture>
#include <QLoggingCategory>
#include <QPromise>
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
constexpr int kLongestWaitMs = 10 * 60'000;
constexpr int kMaxLoadTries = 4;

// Runs `work()` on `pool`, then `done(result)` on `owner`'s thread, unless `owner` is gone.
template <typename Work, typename Done>
void runOn(QThreadPool &pool, QObject *owner, Work work, Done done)
{
    using Result = std::invoke_result_t<Work>;
    auto promise = std::make_shared<QPromise<Result>>();
    promise->future().then(owner, [done = std::move(done)](const Result &result) { done(result); });
    pool.start([promise, work = std::move(work)] {
        promise->start();
        promise->addResult(work());
        promise->finish();
    });
}

} // namespace

ApiBibles::ApiBibles(SongLibrary *songs, BibleLibrary *bibles, ServiceList *services, BibleKeys::StoreFor keys, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_bibles(bibles)
    , m_services(services)
    , m_store(keys(QString::fromLatin1(BibleKeys::kApiBible)))
{
    m_files.setMaxThreadCount(1);
    m_wait.setSingleShot(true);
    m_wait.callOnTimeout(this, &ApiBibles::fetchNext);
    m_look.setSingleShot(true);
    m_look.setInterval(kLookMs);
    m_look.callOnTimeout(this, &ApiBibles::lookForNeeds);
    m_publish.setSingleShot(true);
    m_publish.setInterval(500ms);
    m_publish.callOnTimeout(this, &ApiBibles::publish);
    m_saveAgain.setSingleShot(true);
    m_saveAgain.setInterval(m_firstWaitMs);
    m_saveAgain.callOnTimeout(this, &ApiBibles::save);
    m_hourly.callOnTimeout(this, [this] {
        deleteOldText();
        lookForNeeds();
    });
    m_hourly.start(1h);

    connect(m_songs, &SongLibrary::libraryClosing, this, &ApiBibles::libraryChanged);
    connect(m_songs, &SongLibrary::libraryChanged, this, &ApiBibles::libraryChanged);
    // BibleLibrary also says this when it gets the text from here. The look finds nothing to do then.
    connect(m_bibles, &BibleLibrary::changed, &m_look, qOverload<>(&QTimer::start));
    connect(m_bibles, &BibleLibrary::changed, this, &ApiBibles::changed);   // available
    if (m_services) {
        connect(m_services, &ServiceList::servicesChanged, &m_look, qOverload<>(&QTimer::start));
        connect(m_services, &ServiceList::serviceChanged, &m_look, qOverload<>(&QTimer::start));
        connect(m_services, &ServiceList::storedServiceChanged, &m_look, qOverload<>(&QTimer::start));
    }
    libraryChanged();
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

// The library's text, from its file. Until that is read, nothing is fetched, or it would be fetched twice.
void ApiBibles::libraryChanged()
{
    ++m_library;
    m_client.reset();   // ends the request in flight
    m_inFlight.reset();
    m_queue.clear();
    m_unusable.clear();
    m_refreshing.clear();
    m_refreshed = 0;
    m_wait.stop();
    m_waitMs = m_firstWaitMs;
    m_loaded = false;
    m_loadTries = 0;
    m_unsaved = {};
    m_saveAgain.stop();
    m_chapters.clear();
    publish();
    const Library *library = m_songs ? m_songs->library() : nullptr;
    m_path = library ? apiBiblesPath(library->folder()) : QString();
    if (library)
        load();
}

void ApiBibles::load()
{
    runOn(m_files, this, [path = m_path] { return readApiBibles(path); }, [this, library = m_library](const ApiBiblesFile &file) {
        if (library == m_library)
            loaded(file);
    });
}

void ApiBibles::loaded(const ApiBiblesFile &file)
{
    if (file.state == ApiBiblesFile::State::Unreadable && ++m_loadTries < kMaxLoadTries) {
        QTimer::singleShot(500ms * m_loadTries, this, [this, library = m_library] {
            if (library == m_library)
                load();
        });
        return;
    }
    if (file.state != ApiBiblesFile::State::Ok)
        qCWarning(lcApiBibles) << "the fetched Bible text couldn't be read:" << int(file.state);
    m_loaded = true;
    m_chapters = file.chapters;
    deleteOldText();
    publish();
    lookForNeeds();
}

void ApiBibles::deleteOldText()
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    bool found = false;
    for (FetchedChapter &chapter : m_chapters) {
        if (!chapter.verses.isEmpty() && textAge(chapter.fetchedAt, now) == TextAge::Expired) {
            chapter.verses.clear();
            found = true;
        }
    }
    if (found) {
        publish();
        save();   // which deletes it from the file
    }
}

bool ApiBibles::needed(const ChapterId &id) const
{
    const auto it = m_chapters.constFind(id);
    return it == m_chapters.cend() || textAge(it->fetchedAt, QDateTime::currentDateTimeUtc()) != TextAge::Fresh;
}

QList<ChapterId> ApiBibles::chaptersOf(const QList<ServiceItem> &items) const
{
    QList<ChapterId> out;
    for (const ServiceItem &item : items) {
        if (item.kind != ServiceItem::Kind::Scripture)
            continue;
        for (const QStringList &tried : readingTranslations(item.passage, m_bibles->defaultTranslation(), {})) {
            const ApiText *text = tried.isEmpty() ? nullptr : findApiText(m_bibles->texts().api, tried.first());
            if (!text || itempassage::showsPasted(item.passage, text->abbrev))
                continue;
            for (const auto &[book, chapter] : chaptersIn(parseReference(readingReference(item)).ranges))
                out << ChapterId{text->bibleId, book, chapter};
        }
    }
    return out;
}

// This runs on the GUI thread after each change, so it never waits for another program's lock.
void ApiBibles::lookForNeeds()
{
    m_look.setInterval(kLookMs);   // after a wait for a lock
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library || !m_loaded || m_stopped || !m_bibles || m_bibles->texts().api.isEmpty())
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
    ids.removeIf([this](const ChapterId &id) { return !needed(id); });
    enqueue(ids);
}

void ApiBibles::want(const QString &abbrev, const QList<VerseRange> &ranges)
{
    const ApiText *text = m_bibles ? findApiText(m_bibles->texts().api, abbrev) : nullptr;
    if (!text)
        return;
    QList<ChapterId> ids;
    for (const auto &[book, chapter] : chaptersIn(ranges))
        if (const ChapterId id{text->bibleId, book, chapter}; needed(id))
            ids << id;
    enqueue(ids, true);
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

// Reports once every chapter is here, or once one of them can't be.
void ApiBibles::reportRefresh()
{
    if (m_refreshing.isEmpty() && m_refreshed == 0)
        return;
    const bool failed = !m_problem.isEmpty();
    if (!failed && !m_refreshing.isEmpty())
        return;
    if (m_services)
        m_services->reportScripture(failed ? tr("The scripture wasn't refreshed. %1").arg(m_problem)
                                    : m_refreshed == 1 ? tr("Refreshed 1 chapter from API.Bible.")
                                                       : tr("Refreshed %1 chapters from API.Bible.").arg(m_refreshed));
    m_refreshing.clear();
    m_refreshed = 0;
}

void ApiBibles::tryAgain()
{
    m_stopped = false;
    m_unusable.clear();
    m_notAllowed.clear();
    m_wait.stop();
    m_waitMs = m_firstWaitMs;
    setProblem({});
}

void ApiBibles::enqueue(const QList<ChapterId> &ids, bool first)
{
    qsizetype at = first ? 0 : m_queue.size();
    for (const ChapterId &id : ids) {
        if (m_stopped || m_inFlight == id || m_unusable.contains(id) || m_notAllowed.contains(id.bibleId))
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
    if (!m_loaded || m_inFlight || m_queue.isEmpty() || m_wait.isActive() || m_stopped)
        return;
    if (!m_key) {
        if (std::exchange(m_fetchWaitsForKey, true))
            return;
        withKey(this, [this](const QByteArray &key, const QString &why) {
            m_fetchWaitsForKey = false;
            if (key.isEmpty()) {
                stop(why);
                reportRefresh();
            } else {
                fetchNext();
            }
        });
        return;
    }
    if (!m_client)
        m_client = std::make_unique<ApiBibleClient>(&m_network, m_baseUrl, *m_key);
    const ChapterId id = m_queue.takeFirst();
    m_inFlight = id;
    // Another library, or another key, destroys the client, and then this never runs.
    m_client->chapter(id.bibleId, id.book, id.chapter, [this, id](const ApiBibleChapter &chapter, const ApiBibleError &error) {
        m_inFlight.reset();
        answered(id, chapter, error);
        reportRefresh();
        fetchNext();
        emit changed();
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
    m_keychain.read([store = m_store] {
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
    switch (error.kind) {
    case ApiBibleError::None:
        keep(id, {now, false, chapter.verses});
        break;
    case ApiBibleError::NotFound:
        keep(id, {now, true, {}});
        break;
    case ApiBibleError::BadKey:
        return stop(tr("%1 Check it in Settings > Bibles.").arg(error.message));
    case ApiBibleError::NotAllowed: {
        m_notAllowed.insert(id.bibleId);
        m_queue.removeIf([&id](const ChapterId &other) { return other.bibleId == id.bibleId; });
        QString abbrev;
        for (const ApiText &text : m_bibles->texts().api)
            if (text.bibleId == id.bibleId)
                abbrev = text.abbrev;
        return setProblem(tr("The API.Bible key can't be used for %1. Check the key's Bibles on api.bible.").arg(abbrev));
    }
    case ApiBibleError::Malformed:
        m_unusable.insert(id);
        return setProblem(error.message);
    case ApiBibleError::Busy:
    case ApiBibleError::Offline:
    case ApiBibleError::Server:
        m_queue << id;   // after the others, in case only this one fails
        m_wait.start(m_waitMs);
        m_waitMs = qMin(m_waitMs * 2, kLongestWaitMs);
        return setProblem(error.message);
    }
    m_waitMs = m_firstWaitMs;
    if (m_notAllowed.isEmpty() && m_unusable.isEmpty())   // those are still wrong
        setProblem({});
}

void ApiBibles::stop(const QString &why)
{
    m_stopped = true;
    m_queue.clear();
    m_client.reset();
    setProblem(why);
}

void ApiBibles::setProblem(const QString &problem)
{
    m_problem = problem;
    emit changed();
}

void ApiBibles::keep(const ChapterId &id, const FetchedChapter &chapter)
{
    if (m_refreshing.remove(id))
        ++m_refreshed;
    m_chapters.insert(id, chapter);
    m_unsaved.save.insert(id, chapter);
    save();
    if (m_queue.isEmpty())
        publish();
    else if (!m_publish.isActive())
        m_publish.start();
}

void ApiBibles::publish()
{
    m_publish.stop();
    if (m_bibles)
        m_bibles->setFetched(m_chapters.isEmpty() ? nullptr : std::make_shared<const FetchedChapters>(m_chapters));
}

void ApiBibles::save()
{
    if (m_saving || m_path.isEmpty())
        return;   // what's unsaved goes with the next save
    m_saving = true;
    const ApiBiblesChange change = std::exchange(m_unsaved, {});
    runOn(m_files, this, [path = m_path, change] { return changeApiBibles(path, change, QDateTime::currentDateTimeUtc()); },
          [this, change, library = m_library](const QString &error) {
              m_saving = false;
              if (library != m_library) {
                  if (!m_unsaved.save.isEmpty() || !m_unsaved.removeBibles.isEmpty())
                      save();
                  return;
              }
              if (!error.isEmpty()) {
                  // It's still in memory.
                  m_saveAgain.start();
                  qCWarning(lcApiBibles).noquote() << error;
                  FetchedChapters unsaved = change.save;
                  unsaved.insert(m_unsaved.save);
                  unsaved.removeIf([this](const auto &it) { return m_unsaved.removeBibles.contains(it.key().bibleId); });
                  m_unsaved.save = unsaved;
                  m_unsaved.removeBibles = change.removeBibles + m_unsaved.removeBibles;
              } else if (!m_unsaved.save.isEmpty() || !m_unsaved.removeBibles.isEmpty()) {
                  save();
              }
          });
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
        QSet<QString> bibles;
        for (auto it = m_chapters.cbegin(); it != m_chapters.cend(); ++it)
            bibles << it.key().bibleId;
        for (const QString &bible : std::as_const(bibles))
            removeBible(bible);
        return;
    }
    fetchNext();
    lookForNeeds();
}

void ApiBibles::removeBible(const QString &bibleId)
{
    const auto ofIt = [&bibleId](const auto &it) { return it.key().bibleId == bibleId; };
    m_queue.removeIf([&bibleId](const ChapterId &id) { return id.bibleId == bibleId; });
    if (m_inFlight && m_inFlight->bibleId == bibleId) {
        m_client.reset();
        m_inFlight.reset();
    }
    m_chapters.removeIf(ofIt);
    m_unsaved.save.removeIf(ofIt);
    m_unsaved.removeBibles << bibleId;
    save();
    publish();
    fetchNext();
}

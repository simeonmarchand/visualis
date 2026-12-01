#include "globalsearch.h"

#include "medialibrary.h"
#include "servicelist.h"
#include "songlibrary.h"

#include "library/searchtext.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QElapsedTimer>
#include <QQmlEngine>

using namespace visualis;

namespace {

QString braceless(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

} // namespace

GlobalSearch::GlobalSearch(SongLibrary *songs, MediaLibrary *media, ServiceList *services, QObject *parent)
    : QObject(parent), m_songs(songs), m_media(media), m_services(services)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(kDebounceMs);
    connect(&m_debounce, &QTimer::timeout, this, &GlobalSearch::run);
    m_readRetry.setSingleShot(true);
    m_readRetry.setInterval(kRetryMs);
    connect(&m_readRetry, &QTimer::timeout, this, &GlobalSearch::run);
    m_buildStep.setSingleShot(true);
    connect(&m_buildStep, &QTimer::timeout, this, &GlobalSearch::buildSome);
    if (m_songs) {
        connect(m_songs, &SongLibrary::storedSongsChanged, this, [this] {
            m_songCacheStale = true;
            m_readRetry.stop();   // the search runs again anyway
            if (m_building)
                startBuild();   // what it has read so far may be out of date
            refreshSoon();
        });
    }
    if (m_media)
        connect(m_media, &MediaLibrary::snapshotChanged, this, &GlobalSearch::refreshSoon);
    if (m_services) {
        connect(m_services, &ServiceList::servicesChanged, this, &GlobalSearch::refreshSoon);
        connect(m_services, &ServiceList::serviceChanged, this, &GlobalSearch::refreshSoon);
    }
}

GlobalSearch *GlobalSearch::create(QQmlEngine *qml, QJSEngine *)
{
    return new GlobalSearch(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                            qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"),
                            qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"));
}

void GlobalSearch::setQuery(const QString &query)
{
    if (query == m_query)
        return;
    m_query = query;
    emit queryChanged();
    if (!searchKey(m_query).isEmpty()) {
        m_debounce.start();
        return;
    }
    m_debounce.stop();
    clearResults();
}

void GlobalSearch::clearResults()
{
    m_readRetry.stop();
    m_resultsKey.clear();
    m_songResults.clear();
    m_mediaResults.clear();
    m_serviceResults.clear();
    m_itemResults.clear();
    m_totals.clear();
    emit resultsChanged();
}

void GlobalSearch::searchNow()
{
    m_debounce.stop();
    if (!searchKey(m_query).isEmpty())
        run();
}

// Runs the search again after the debounce, if there's one showing.
void GlobalSearch::refreshSoon()
{
    if (!searchKey(m_query).isEmpty())
        m_debounce.start();
}

void GlobalSearch::run()
{
    const QString queryKey = searchKey(m_query);
    if (m_songCacheStale) {
        // Searches once the cache is built. Until then the results stay, if they're this
        // query's: another query's would be wrong.
        if (!m_building)
            startBuild();
        if (!m_resultsKey.isEmpty() && queryKey != m_resultsKey)
            clearResults();
        return;
    }
    const QVariantList songs = m_songResults, media = m_mediaResults, services = m_serviceResults, items = m_itemResults;
    const QVariantMap totals = m_totals;
    const bool sameQuery = queryKey == m_resultsKey;
    m_resultsKey = queryKey;
    findSongs(queryKey);
    findMedia(queryKey);
    findServices(queryKey, sameQuery);
    // The same results again (another service edit, say) aren't news to the panel.
    if (songs != m_songResults || media != m_mediaResults || services != m_serviceResults
        || items != m_itemResults || totals != m_totals)
        emit resultsChanged();
}

void GlobalSearch::startBuild()
{
    m_building = true;
    m_built.clear();
    m_builtUpTo = QUuid();
    m_buildStep.start(0);
}

void GlobalSearch::buildSome()
{
    QElapsedTimer budget;
    budget.start();
    // Fetched each step: another library may have opened since the last one.
    visualis::Library *library = m_songs ? m_songs->library() : nullptr;
    while (library) {
        const std::optional<QList<SongText>> read = SongStore(*library).texts(m_builtUpTo, kBuildBatch);
        if (!read) {
            // Not the end of the library: try this batch again, while a search wants it. The
            // old cache and results stay until a build finishes.
            if (searchKey(m_query).isEmpty())
                m_building = false;
            else
                m_buildStep.start(kRetryMs);
            return;
        }
        const QList<SongText> &texts = *read;
        for (const SongText &t : texts) {
            CachedSong song{t.id, t.title, searchKey(t.title), t.slides, {}};
            song.slideKeys.reserve(t.slides.size());
            for (const QString &slide : t.slides)
                song.slideKeys << searchKey(slide);
            m_built << std::move(song);
        }
        if (texts.size() < kBuildBatch)
            break;
        m_builtUpTo = texts.last().id;
        if (budget.elapsed() >= kBuildBudgetMs) {
            m_buildStep.start(0);
            return;
        }
    }
    std::sort(m_built.begin(), m_built.end(), [](const CachedSong &a, const CachedSong &b) {
        const int byTitle = a.title.compare(b.title, Qt::CaseInsensitive);
        return byTitle != 0 ? byTitle < 0 : a.id < b.id;
    });
    m_songCache = std::move(m_built);
    m_built.clear();
    m_building = false;
    m_songCacheStale = false;
    if (!searchKey(m_query).isEmpty())
        run();
}

void GlobalSearch::findSongs(const QString &queryKey)
{
    struct Found {
        int score;
        const CachedSong *song;
        qsizetype slide;   // the first with the query in it, or -1
    };
    QList<Found> found;
    const int lyricMatch = lyricScore(queryKey);
    for (const CachedSong &song : std::as_const(m_songCache)) {
        // Lyrics match on the whole query, as a phrase within one slide: a remembered line,
        // not words scattered through the song.
        qsizetype slide = -1;
        for (qsizetype i = 0; i < song.slideKeys.size() && slide < 0; ++i) {
            if (song.slideKeys[i].contains(queryKey))
                slide = i;
        }
        const int score = std::max(fuzzyScore(song.titleKey, queryKey), slide < 0 ? 0 : lyricMatch);
        if (score > 0)
            found << Found{score, &song, slide};
    }
    // Best first; equals stay in the cache's order, by title.
    std::stable_sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.score > b.score; });
    m_totals.insert("songs", found.size());
    m_songResults.clear();
    for (const Found &f : found.first(std::min<qsizetype>(found.size(), kGroupLimit))) {
        const QString snippet = f.slide < 0 ? QString() : f.song->slides[f.slide].split(u'\n', Qt::SkipEmptyParts).join(QStringLiteral(" / "));
        m_songResults << QVariantMap{{"id", braceless(f.song->id)}, {"title", f.song->title}, {"snippet", snippet}};
    }
}

void GlobalSearch::findMedia(const QString &queryKey)
{
    m_mediaResults.clear();
    int media = 0;
    if (m_media) {
        for (const MediaAsset &a : m_media->allAssets()) {
            if (hasEveryWord(searchKey(a.originalName), queryKey) && ++media <= kGroupLimit)
                m_mediaResults << m_media->assetMap(a);
        }
    }
    m_totals.insert("media", media);
}

void GlobalSearch::findServices(const QString &queryKey, bool sameQuery)
{
    const auto clear = [this] {
        m_serviceResults.clear();
        m_itemResults.clear();
        m_totals.insert("services", 0);
        m_totals.insert("items", 0);
    };
    if (!m_songs || !m_songs->library() || !m_services) {
        clear();
        return;
    }
    // Items first: their read never waits on another program's lock. When it fails, the
    // service list's read (which would wait) is skipped too, what this query found last
    // time stays, and the search runs again shortly.
    const ServiceStore::ItemSearch found = ServiceStore(*m_songs->library()).searchItems(m_query, kGroupLimit);
    if (!found.ok) {
        if (!sameQuery)
            clear();
        m_readRetry.start();
        return;
    }
    m_readRetry.stop();
    clear();

    QHash<QString, QString> dates;   // by service id, as ServiceList shows them
    int services = 0;
    for (const QVariant &v : m_services->services()) {
        const QVariantMap service = v.toMap();
        dates.insert(service.value("id").toString(), service.value("date").toString());
        if (hasEveryWord(searchKey(service.value("title").toString()), queryKey) && ++services <= kGroupLimit)
            m_serviceResults << service;
    }
    m_totals.insert("services", services);

    for (const ItemMatch &m : found.matches) {
        const QString serviceId = braceless(m.service.id);
        m_itemResults << QVariantMap{{"serviceId", serviceId}, {"serviceTitle", m.service.title},
                                     {"serviceDate", dates.value(serviceId)}, {"itemId", braceless(m.itemId)},
                                     {"title", m.title}, {"kind", kindName(m.kind)}};
    }
    m_totals.insert("items", found.total);
}

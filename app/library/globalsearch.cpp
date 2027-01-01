#include "globalsearch.h"

#include "medialibrary.h"
#include "songlibrary.h"

#include "library/searchtext.h"
#include "scripture/apibibles.h"
#include "scripture/biblelibrary.h"
#include "scripture/biblesource.h"
#include "scripture/reference.h"
#include "song/songstore.h"
#include "template/overrides.h"

#include <QElapsedTimer>
#include <QQmlEngine>
#include <QRegularExpression>

#include <algorithm>

using namespace visualis;

namespace {

// Search reads each slide as its lyric, then the slide's own text for each box added to the
// template (#504), each on its own line, so the snippet shows that text after the lyric.
QStringList searchedSlides(const SongText &t)
{
    QStringList out = t.slides;
    for (qsizetype i = 0; i < out.size(); ++i) {
        for (const QString &text : overrides::regionTexts(t.slideOverrides.value(i))) {
            if (!text.isEmpty())
                out[i] += QLatin1Char('\n') + text;
        }
    }
    return out;
}

QString braceless(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

} // namespace

GlobalSearch::GlobalSearch(SongLibrary *songs, MediaLibrary *media, BibleLibrary *bibles, QObject *parent)
    : QObject(parent), m_songs(songs), m_media(media), m_bibles(bibles)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(kDebounceMs);
    connect(&m_debounce, &QTimer::timeout, this, &GlobalSearch::run);
    m_buildStep.setSingleShot(true);
    connect(&m_buildStep, &QTimer::timeout, this, &GlobalSearch::buildSome);
    if (m_songs) {
        connect(m_songs, &SongLibrary::storedSongsChanged, this, &GlobalSearch::songsStored);
        // Style edits save often and don't change what's searched; box text does.
        connect(m_songs, &SongLibrary::slideOverridesSaved, this, [this](const QList<Song> &songs) {
            if (std::any_of(songs.cbegin(), songs.cend(), [this](const Song &song) { return searchesDifferently(song); }))
                songsStored();
        });
    }
    if (m_media)
        connect(m_media, &MediaLibrary::snapshotChanged, this, &GlobalSearch::refreshSoon);
    m_passage.setBibles(bibles);
    if (m_bibles)
        connect(m_bibles, &BibleLibrary::changed, this, &GlobalSearch::refreshSoon);   // another default translation
}

GlobalSearch::~GlobalSearch() = default;

void GlobalSearch::songsStored()
{
    m_songCacheStale = true;
    if (m_building)
        startBuild();   // what it has read so far may be out of date
    refreshSoon();
}

bool GlobalSearch::searchesDifferently(const Song &song) const
{
    // A stale cache is rebuilt by the next search anyway. A rebuild under way reads a song it
    // hasn't reached yet as it is now, so only a song it has already read can be out of date.
    if (m_songCacheStale && !m_building)
        return false;
    const QList<CachedSong> &songs = m_building ? m_built : m_songCache;
    const auto cached = std::find_if(songs.cbegin(), songs.cend(), [&](const CachedSong &c) { return c.id == song.id; });
    if (cached == songs.cend())
        return !m_building;
    SongText text{song.id, song.title, {}, {}};
    for (const Group &g : song.groups) {
        QList<QJsonObject> slideOverrides = g.slideOverrides;
        slideOverrides.resize(g.slides.size());
        text.slides += g.slides;
        text.slideOverrides += slideOverrides;
    }
    return searchedSlides(text) != cached->slides;
}

GlobalSearch *GlobalSearch::create(QQmlEngine *qml, QJSEngine *)
{
    auto *search = new GlobalSearch(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                                    qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"),
                                    qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary"));
    search->m_passage.setFetcher(qml->singletonInstance<ApiBibles *>("Visualis.Ui", "ApiBibles"));
    return search;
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
    m_resultsKey.clear();
    m_results = {};
    m_versesFor = {};
    m_passage.setText(m_query);
    emit resultsChanged();
}

void GlobalSearch::clearLibraryResults()
{
    m_resultsKey.clear();
    m_results.songs.clear();
    m_results.media.clear();
    m_results.totals.remove(QStringLiteral("songs"));
    m_results.totals.remove(QStringLiteral("media"));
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
    const Results before = m_results;
    // 1. The Bible row and verses, which need no cache.
    findBible();
    findVerses();
    // 2. The libraries, once the cache is built. Until then their results stay if they're this
    //    query's: another query's would be wrong.
    if (!m_songCacheStale) {
        m_resultsKey = queryKey;
        findSongs(queryKey);
        findMedia(queryKey);
    } else {
        if (!m_building)
            startBuild();
        if (!m_resultsKey.isEmpty() && queryKey != m_resultsKey)
            clearLibraryResults();
    }
    // 3. Tell the panel what changed: the lists and the verse total, and the other totals
    //    once the cache is built. The same results again (a media change that matches nothing,
    //    say) aren't news; nor are the library totals alone while the cache builds, since the
    //    run after it brings them all. The verse total is compared as a number: none and 0 are
    //    the same.
    Results news = m_results;
    if (m_songCacheStale)
        news.totals = before.totals;
    const bool versesTotalChanged = before.totals.value("verses").toInt() != m_results.totals.value("verses").toInt();
    if (news != before || versesTotalChanged)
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
            CachedSong song{t.id, t.title, searchKey(t.title), searchedSlides(t), {}};
            song.slideKeys.reserve(song.slides.size());
            for (const QString &slide : std::as_const(song.slides))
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
    // Titles with every word of the query, then songs with the query in their lyrics, then
    // titles that only match fuzzily; within each, by fuzzyScore.
    enum Band { FuzzyTitle, Lyric, TitleWords };
    struct Found {
        Band band;
        int score;
        const CachedSong *song;
        qsizetype slide;   // the first with the query in it, or -1
    };
    QList<Found> found;
    for (const CachedSong &song : std::as_const(m_songCache)) {
        // Lyrics match on the whole query, as a phrase within one slide: a remembered line,
        // not words scattered through the song.
        qsizetype slide = -1;
        for (qsizetype i = 0; i < song.slideKeys.size() && slide < 0; ++i) {
            if (song.slideKeys[i].contains(queryKey))
                slide = i;
        }
        const int score = fuzzyScore(song.titleKey, queryKey);
        const Band band = hasEveryWord(song.titleKey, queryKey) ? TitleWords : slide >= 0 ? Lyric : FuzzyTitle;
        if (score > 0 || slide >= 0)
            found << Found{band, score, &song, slide};
    }
    // Best first; equals stay in the cache's order, by title.
    std::stable_sort(found.begin(), found.end(), [](const Found &a, const Found &b) {
        return a.band != b.band ? a.band > b.band : a.score > b.score;
    });
    m_results.totals.insert("songs", int(found.size()));
    m_results.songs.clear();
    for (const Found &f : found.first(std::min<qsizetype>(found.size(), kGroupLimit))) {
        const QString snippet = f.slide < 0 ? QString() : f.song->slides[f.slide].split(u'\n', Qt::SkipEmptyParts).join(QStringLiteral(" / "));
        m_results.songs << QVariantMap{{"id", braceless(f.song->id)}, {"title", f.song->title}, {"snippet", snippet}};
    }
}

void GlobalSearch::findMedia(const QString &queryKey)
{
    QList<std::pair<int, MediaAsset>> found;
    if (m_media) {
        for (const MediaAsset &a : m_media->allAssets()) {
            if (const int score = fuzzyScore(searchKey(a.originalName), queryKey); score > 0)
                found.append({score, a});
        }
    }
    // Best first; equals in the media pane's order.
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    m_results.totals.insert("media", int(found.size()));
    m_results.media.clear();
    for (const auto &[score, asset] : found.first(std::min<qsizetype>(found.size(), kGroupLimit)))
        m_results.media << m_media->assetMap(asset);
}

void GlobalSearch::findBible()
{
    m_results.bible.clear();
    // A chapter after the book's name, so a book alone ("John", "1 John") stays a song search.
    static const QRegularExpression chapter(QStringLiteral("\\p{L}.*\\d"));
    m_passage.setText(m_query);
    if (m_passage.ok() && chapter.match(m_passage.query()).hasMatch())
        m_results.bible << QVariantMap{{"reference", m_passage.reference()}, {"query", m_passage.query()}};
    m_results.totals.insert("bible", int(m_results.bible.size()));
}

void GlobalSearch::findVerses()
{
    // A song or media change runs the search again, but can't change the verses: skip the find,
    // which holds the GUI thread.
    BibleTexts texts = m_bibles ? m_bibles->texts() : BibleTexts{};
    texts.fetched.reset();   // it isn't searched, and chapters can arrive at any time
    // For an API.Bible translation, this Mac has only the chapters that readings name, so a search would mislead.
    const QString translation = !m_bibles ? QString()
                                : findApiText(texts.api, m_bibles->defaultTranslation()) ? m_bibles->fallbackTranslation()
                                                                                         : m_bibles->defaultTranslation();
    const QStringList searchedFor{m_query, translation};
    const bool sameTexts = !m_verseSource || (m_bibles && m_verseSource->texts() == texts);
    if (searchedFor == m_versesFor && sameTexts)
        return;
    m_versesFor = searchedFor;
    m_results.verses.clear();
    m_results.versesInstead = m_bibles && translation != m_bibles->defaultTranslation() ? translation : QString();
    int total = 0;
    const qsizetype letters = std::count_if(m_query.cbegin(), m_query.cend(), [](QChar c) { return c.isLetter(); });
    if (m_bibles && letters >= kVerseMinLetters) {
        // The index is opened again only for other texts, so a missing one is reported once.
        if (!m_verseSource || !sameTexts)
            m_verseSource = std::make_unique<BibleSource>(texts);
        // As typed: a space after the last word means it's finished.
        const VerseMatches found = m_verseSource->findVerses(translation, m_query, kGroupLimit);
        if (m_verseSource->takeUnreadable())
            m_bibles->readInstalledSoon();
        total = found.total;
        for (const Verse &v : found.verses) {
            const QString reference = formatReference({VerseRange{v.book, v.chapter, v.verse, v.chapter, v.verseEnd}});
            m_results.verses << QVariantMap{{"reference", reference}, {"query", reference},
                                            {"translation", translation}, {"snippet", v.text}};
        }
    }
    m_results.totals.insert("verses", total);
}

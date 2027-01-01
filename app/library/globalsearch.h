#pragma once

#include "scripture/passagequery.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUuid>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class MediaLibrary;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class BibleSource;
struct Song;
}

// The toolbar's one search (#160): the libraries, not the services (#183). Songs by title
// and lyrics, media, a reading when the query is a reference (#206), and verses by their words
// (#239). Results update about 120 ms after the operator stops typing, at most 50 per group,
// best match first (fuzzyScore, searchtext.h). Lyrics are matched against case-folded text
// cached per song, rebuilt after the songs change.
//
// Sermons (Phase 5) become a group of their own here: a find step in run(), a list in
// Results with its property and getter, and an entry in totals (if its find doesn't wait on
// the song cache, compare its total in run()'s change check as the verse total is; if it
// does, clear it in clearLibraryResults()); in SearchPanel, a _groupInfo
// entry, its place in groups, and its cases where rows differ by group (keyOf, openResult,
// add, iconFor, titleOf, detailOf, and the delegate's tooltip and Show button).
class GlobalSearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    // {id, title, snippet}: songs whose title has every word of the query, then songs with
    // the query as a phrase in a slide, then titles that only match fuzzily; within each,
    // best fuzzyScore first, equals by title. The snippet is the first slide with the query,
    // its lines joined by " / ", or empty.
    Q_PROPERTY(QVariantList songs READ songs NOTIFY resultsChanged)
    // {id, name, kind, thumbnail, details}, as MediaLibrary.assets has them, by how well
    // the name matches.
    Q_PROPERTY(QVariantList media READ media NOTIFY resultsChanged)
    // {reference, query} for the query as a reading, when the query can be read as a reference
    // with a chapter ("Rom 8:28-39", not "John", which may be a song). `reference` is its
    // display form and `query` the text to add it with.
    Q_PROPERTY(QVariantList bible READ bible NOTIFY resultsChanged)
    // The reading's passage and the translation picked for it (#637). It updates with the query, as the results do.
    // Picking a translation doesn't change the results.
    Q_PROPERTY(PassageQuery *passage READ passage CONSTANT)
    // {reference, query, translation, snippet}: verses of the church's default translation
    // with every word of the query (BibleSource::findVerses), the phrase first, then in Bible
    // order. `reference` is the verse's display form ("John 3:16"), `query` the text to add it
    // with, `snippet` the verse. When the default comes from API.Bible, which can't be searched (#208), these are
    // verses of the fallback, and `versesInstead` names the fallback. Otherwise `versesInstead` is empty. There are
    // no verses for a query of under kVerseMinLetters letters.
    Q_PROPERTY(QVariantList verses READ verses NOTIFY resultsChanged)
    Q_PROPERTY(QString versesInstead READ versesInstead NOTIFY resultsChanged)
    // {bible, songs, media, verses}: how many matched in each group, before the cap.
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY resultsChanged)

public:
    // `bibles` names the church's default translation; without it, KJV.
    GlobalSearch(SongLibrary *songs, MediaLibrary *media, BibleLibrary *bibles = nullptr, QObject *parent = nullptr);
    ~GlobalSearch() override;
    static GlobalSearch *create(QQmlEngine *qml, QJSEngine *);

    static constexpr int kGroupLimit = 50;
    static constexpr int kDebounceMs = 120;
    static constexpr int kBuildBudgetMs = 5;
    static constexpr int kBuildBatch = 25;   // songs read per query
    static constexpr int kRetryMs = 500;   // after a read failed
    static constexpr int kVerseMinLetters = 3;

    // Searches for the query now, without the pause (Enter in the search field).
    Q_INVOKABLE void searchNow();

    QString query() const { return m_query; }
    void setQuery(const QString &query);
    QVariantList songs() const { return m_results.songs; }
    QVariantList media() const { return m_results.media; }
    QVariantList bible() const { return m_results.bible; }
    PassageQuery *passage() { return &m_passage; }
    QVariantList verses() const { return m_results.verses; }
    QString versesInstead() const { return m_results.versesInstead; }
    QVariantMap totals() const { return m_results.totals; }

signals:
    void queryChanged();
    void resultsChanged();

private:
    // A song as search compares it: its texts and their searchKeys, side by side.
    struct CachedSong {
        QUuid id;
        QString title;
        QString titleKey;
        QStringList slides;
        QStringList slideKeys;
    };

    // What the properties show, as one value, so run() can tell whether it changed.
    struct Results {
        QVariantList songs;
        QVariantList media;
        QVariantList bible;
        QVariantList verses;
        QString versesInstead;
        QVariantMap totals;
        bool operator==(const Results &) const = default;
    };

    // The stored songs changed: the cache is rebuilt for the next search.
    void songsStored();
    // Whether `song` now searches differently from the copy search has read (a slide's box text,
    // #504), so the cache needs rebuilding.
    bool searchesDifferently(const visualis::Song &song) const;
    void refreshSoon();
    void run();
    void clearResults();
    // Songs and media only, and their totals: the Bible row needs no cache.
    void clearLibraryResults();
    // The song cache is read and folded a batch at a time, for at most kBuildBudgetMs per
    // event, so a big library never holds the GUI thread (docs/benchmarks/2026-11-30-global-search.md).
    void startBuild();
    void buildSome();
    void findSongs(const QString &queryKey);
    void findMedia(const QString &queryKey);
    void findBible();
    void findVerses();

    QPointer<SongLibrary> m_songs;
    QPointer<MediaLibrary> m_media;
    QPointer<BibleLibrary> m_bibles;
    QString m_query;
    QTimer m_debounce;
    QList<CachedSong> m_songCache;   // by title
    bool m_songCacheStale = true;
    // The cache being built: what's read so far, and the id it's read up to.
    bool m_building = false;
    QList<CachedSong> m_built;
    QUuid m_builtUpTo;
    QTimer m_buildStep;
    Results m_results;
    PassageQuery m_passage;
    // Opened on the first verse search. A find runs on the GUI thread after the 120 ms pause and
    // holds it for up to ~55 ms for common words (debug, M1; docs/benchmarks/2026-12-08-bible-full-text.md).
    std::unique_ptr<visualis::BibleSource> m_verseSource;
    QStringList m_versesFor;   // the query and translation the verse results are for
    QString m_resultsKey;   // the query's searchKey the results are for; empty when cleared
};

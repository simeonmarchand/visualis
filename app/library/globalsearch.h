#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUuid>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class BibleLibrary;
class MediaLibrary;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

// The toolbar's one search (#160): the libraries, not the services (#183). Songs by title
// and lyrics, media, and a reading when the query is a reference (#206). Results update
// about 120 ms after the operator stops typing, at most 50 per group, best match first
// (fuzzyScore, searchtext.h). Lyrics are matched against case-folded text cached per song,
// rebuilt after the songs change.
//
// Sermons (Phase 5) and full-text Bible search (#211) become groups of their own here: a find
// step in run(), a results property, an entry in totals, and a row in SearchPanel's groups.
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
    // {reference, query, translation}: the query as a reading, when it reads as a reference
    // with a chapter ("Rom 8:28-39", not "John", which may be a song). `reference` is its
    // display form, `query` the text to add it with, `translation` the church's default.
    Q_PROPERTY(QVariantList bible READ bible NOTIFY resultsChanged)
    // {bible, songs, media}: how many matched in each group, before the cap.
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY resultsChanged)

public:
    // `bibles` names the church's default translation; without it, KJV.
    GlobalSearch(SongLibrary *songs, MediaLibrary *media, BibleLibrary *bibles = nullptr, QObject *parent = nullptr);
    static GlobalSearch *create(QQmlEngine *qml, QJSEngine *);

    static constexpr int kGroupLimit = 50;
    static constexpr int kDebounceMs = 120;
    static constexpr int kBuildBudgetMs = 5;
    static constexpr int kBuildBatch = 25;   // songs read per query
    static constexpr int kRetryMs = 500;   // after a read failed

    // Searches for the query now, without the pause (Enter in the search field).
    Q_INVOKABLE void searchNow();

    QString query() const { return m_query; }
    void setQuery(const QString &query);
    QVariantList songs() const { return m_songResults; }
    QVariantList media() const { return m_mediaResults; }
    QVariantList bible() const { return m_bibleResults; }
    QVariantMap totals() const { return m_totals; }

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
    QVariantList m_songResults;
    QVariantList m_mediaResults;
    QVariantList m_bibleResults;
    QVariantMap m_totals;
    QString m_resultsKey;   // the query's searchKey the results are for; empty when cleared
};

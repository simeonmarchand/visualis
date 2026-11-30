#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUuid>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class MediaLibrary;
class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;

// The toolbar's one search (#160): songs by title and lyrics, media, services, and service
// items. Results update about 120 ms after the operator stops typing, at most 50 per group.
// Lyrics are matched against case-folded text cached per song (searchtext.h), rebuilt
// after the songs change.
class GlobalSearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    // {id, title, snippet}: songs whose title has every word of the query, then songs with
    // the query in a slide; each by title. The snippet is the first slide with the query,
    // its lines joined by " / ", or empty.
    Q_PROPERTY(QVariantList songs READ songs NOTIFY resultsChanged)
    // {id, name, kind, thumbnail, details}, as MediaLibrary.assets has them.
    Q_PROPERTY(QVariantList media READ media NOTIFY resultsChanged)
    // {id, title, date}, as ServiceList.services has them.
    Q_PROPERTY(QVariantList services READ services NOTIFY resultsChanged)
    // {serviceId, serviceTitle, serviceDate, itemId, title, kind}, newest service first.
    Q_PROPERTY(QVariantList items READ items NOTIFY resultsChanged)
    // {songs, media, services, items}: how many matched in each group, before the cap.
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY resultsChanged)

public:
    GlobalSearch(SongLibrary *songs, MediaLibrary *media, ServiceList *services, QObject *parent = nullptr);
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
    QVariantList services() const { return m_serviceResults; }
    QVariantList items() const { return m_itemResults; }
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
    // The song cache is read and folded a batch at a time, for at most kBuildBudgetMs per
    // event, so a big library never holds the GUI thread (docs/benchmarks/2026-11-30-global-search.md).
    void startBuild();
    void buildSome();
    void findSongs(const QString &queryKey);
    void findMedia(const QString &queryKey);
    // Services as ServiceList lists them, and items from the library, read each time: there
    // are few.
    // `sameQuery`: the results shown are this query's, so a failed read can leave them.
    void findServices(const QString &queryKey, bool sameQuery);

    QPointer<SongLibrary> m_songs;
    QPointer<MediaLibrary> m_media;
    QPointer<ServiceList> m_services;
    QString m_query;
    QTimer m_debounce;
    QList<CachedSong> m_songCache;   // by title
    bool m_songCacheStale = true;
    // The cache being built: what's read so far, and the id it's read up to.
    bool m_building = false;
    QList<CachedSong> m_built;
    QUuid m_builtUpTo;
    QTimer m_buildStep;
    QTimer m_readRetry;   // runs the search again after the item read failed
    QVariantList m_songResults;
    QVariantList m_mediaResults;
    QVariantList m_serviceResults;
    QVariantList m_itemResults;
    QVariantMap m_totals;
    QString m_resultsKey;   // the query's searchKey the results are for; empty when cleared
};

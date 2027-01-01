#pragma once

#include "pco/keychaincalls.h"
#include "scripture/apibibleclient.h"
#include "scripture/apibiblestore.h"
#include "scripture/biblekeys.h"
#include "service/service.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class BibleLibrary;
class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;

// Fetches the chapters that readings in API.Bible translations need, ahead of time (#208, Phase 4 spec section 8).
//
// It checks the open service and the services of the next 14 days whenever a service, the translations or the library
// changes. It requests one chapter at a time and never requests the same one twice. It reads the key from the
// Keychain once, and only when there is a chapter to fetch. Going live never makes a request. Text that arrives goes
// to BibleLibrary. A live reading keeps its words, as it does when an installed text is read late.
class ApiBibles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether the library has a translation from API.Bible.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool fetching READ fetching NOTIFY changed)
    // Tells the operator why chapters can't be fetched now. Empty when nothing is wrong.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    ApiBibles(SongLibrary *songs, BibleLibrary *bibles, ServiceList *services, BibleKeys::StoreFor keys,
              QObject *parent = nullptr);
    ~ApiBibles() override;
    static ApiBibles *create(QQmlEngine *qml, QJSEngine *);

    bool available() const;
    bool fetching() const { return m_inFlight.has_value() || !m_queue.isEmpty(); }
    QString problem() const;

    // Fetches the missing chapters of `ranges` before any others, because the operator is waiting for them. It skips
    // the wait after an error. It does nothing for a translation that doesn't come from API.Bible.
    void want(const QString &abbrev, const QList<visualis::VerseRange> &ranges);
    // Whether the chapters of `ranges` that can't be shown now are still going to be fetched.
    struct Outlook {
        enum Kind {
            NotMissing,   // they're here, or the translation doesn't come from API.Bible
            OnTheWay,
            NotAsked,     // want() gets them
            Later,        // after an error, which `why` says; want() tries at once
            Never,        // not until the operator changes something; `why` says what is wrong
        };
        Kind kind = NotMissing;
        QString why;
    };
    Outlook outlook(const QString &abbrev, const QList<visualis::VerseRange> &ranges) const;
    // The same for the readings in `items`: that of the chapter that is worst off.
    Outlook outlook(const QList<visualis::ServiceItem> &items) const;
    // Fetches every chapter of the service's readings again, even after an error. ServiceList reports the
    // result.
    Q_INVOKABLE void refreshService(const QString &serviceId);
    // Requests the English Bibles that the key can use. `done` gets the list, or the reason there is none. It doesn't
    // run if `context` is destroyed or the list is requested again first.
    void listBibles(QObject *context, ApiBibleClient::Done<visualis::ApiBibleList> done);
    // Call this when the key was saved or removed. Removing the key deletes all the text.
    void keyChanged(bool removed);
    // Call this when a translation was removed. It deletes the translation's text.
    void removeBible(const QString &bibleId);

    // For tests. Sets another address and a shorter first wait after an error.
    void setBaseUrl(const QUrl &url) { m_baseUrl = url; }
    void setFirstWaitMs(int ms)
    {
        m_firstWaitMs = ms;
        m_store.setRetryMs(ms);
    }

signals:
    void changed();

private:
    void closeLibrary();
    void openLibrary();
    void lookForNeeds();
    // Calls `visit` for each translation that a reading in `items` shows, unless it shows pasted text for it.
    void forEachShown(const QList<visualis::ServiceItem> &items,
                      const std::function<void(const QString &abbrev, const QString &reference)> &visit) const;
    // The API.Bible chapters that the readings in `items` show.
    QList<visualis::ChapterId> chaptersOf(const QList<visualis::ServiceItem> &items) const;
    // The chapters of `reference` in `abbrev`, if that translation comes from API.Bible.
    QList<visualis::ChapterId> chaptersOf(const QString &abbrev, const QString &reference) const;
    bool needed(const visualis::ChapterId &id) const;
    void enqueue(const QList<visualis::ChapterId> &ids, bool first = false);
    // Drops the chapters that `which` picks: their requests and errors, and the wait if nothing is left to fetch.
    void forget(const std::function<bool(const visualis::ChapterId &)> &which);
    bool waits(const visualis::ChapterId &id) const;   // after its own error
    void waitWithAll(ApiBibleError::Kind kind, const QString &why);
    void endWait();
    void fetchNext();
    // Passes the key to `done`, and reads it from the Keychain first if that hasn't happened yet. If there is no key,
    // `key` is empty and `why` gives the reason. `done` doesn't run if `context` is destroyed first.
    using KeyDone = std::function<void(const QByteArray &key, const QString &why)>;
    void withKey(QObject *context, KeyDone done);
    void readKey();
    void answered(const visualis::ChapterId &id, const visualis::ApiBibleChapter &chapter, const ApiBibleError &error);
    void stop(const QString &why);
    void tryAgain();
    void keep(const visualis::ChapterId &id, const visualis::FetchedChapter &chapter);
    void publish();
    void reportRefresh(const QString &report);
    void refreshFailed(const QString &why);

    QPointer<SongLibrary> m_songs;
    QPointer<BibleLibrary> m_bibles;
    QPointer<ServiceList> m_services;
    const std::shared_ptr<const CredentialStore> m_keys;
    QUrl m_baseUrl = ApiBibleClient::defaultBaseUrl();
    QNetworkAccessManager m_network;
    KeychainCalls m_keychain{this};
    ApiBibleStore m_store;

    std::optional<QByteArray> m_key;
    int m_keyUse = 0;   // changes when the key does, so a read of the old one is dropped
    struct KeyWaiter {
        QPointer<QObject> context;
        KeyDone done;
    };
    QList<KeyWaiter> m_keyWaiters;   // not empty while the key is being read
    bool m_fetchWaitsForKey = false;
    std::unique_ptr<ApiBibleClient> m_client;
    std::unique_ptr<ApiBibleClient> m_listClient;
    int m_listing = 0;   // changes with each listBibles()

    QList<visualis::ChapterId> m_queue;
    std::optional<visualis::ChapterId> m_inFlight;
    QList<visualis::ChapterId> m_added;   // queued since that request started
    // The reasons why chapters can't be fetched. Each one is empty when it doesn't apply.
    QString m_stopped;                                // nothing can be: no key, or a bad one
    QString m_waitsAfter;                             // no connection, or no requests left: m_wait holds up every chapter
    struct Retry {
        QString why;
        int waitMs = 0;
        QDeadlineTimer until;
    };
    QHash<visualis::ChapterId, Retry> m_retries;      // the server failed on this chapter, so only this one waits
    QHash<QString, QString> m_notAllowed;             // by Bible: the key can't use it
    QHash<visualis::ChapterId, QString> m_unusable;   // the answer couldn't be read, so asking again wouldn't help
    QSet<visualis::ChapterId> m_refreshing;   // what "Refresh scripture" still waits for
    int m_refreshed = 0;
    int m_firstWaitMs = 30'000;
    ApiBibleError::Kind m_waitKind = ApiBibleError::None;   // why every chapter waits
    int m_waited = 0;     // how many waits for that reason have run out
    QTimer m_wait;
    QTimer m_retry;       // until the first of m_retries is due
    QTimer m_look;        // gathers a burst of changes into one look at the services
    QTimer m_publish;     // gathers the chapters of a long queue, since each change renders the readings again
    QTimer m_hourly;      // text gets due and expires while the app runs
};

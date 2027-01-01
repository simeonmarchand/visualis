#pragma once

#include "pco/keychaincalls.h"
#include "scripture/apibibleclient.h"
#include "scripture/apibiblestore.h"
#include "scripture/biblekeys.h"
#include "service/service.h"

#include <QNetworkAccessManager>
#include <QHash>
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

// Gets the chapters that readings in API.Bible translations need, ahead of time (#208, Phase 4 spec section 8).
//
// It looks at the open service and the services of the next 14 days whenever one of them, the translations or the
// library changes. It asks for one chapter at a time and never for the same one twice. The key is read from the
// Keychain once, and only when there's a chapter to get. Going live never makes a request. Text that arrives goes
// to BibleLibrary, and a live reading keeps its words, as it does for an installed text that is read late.
class ApiBibles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether the library has a translation from API.Bible.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool fetching READ fetching NOTIFY changed)
    // Why chapters can't be fetched now, for the operator. Empty when nothing is wrong.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    ApiBibles(SongLibrary *songs, BibleLibrary *bibles, ServiceList *services, BibleKeys::StoreFor keys,
              QObject *parent = nullptr);
    ~ApiBibles() override;
    static ApiBibles *create(QQmlEngine *qml, QJSEngine *);

    bool available() const;
    bool fetching() const { return m_inFlight.has_value() || !m_queue.isEmpty(); }
    QString problem() const;

    // Gets the chapters of `ranges` that aren't here, before any others, and without the wait after an error,
    // because the operator is waiting for them. Does nothing for a translation that doesn't come from API.Bible.
    void want(const QString &abbrev, const QList<visualis::VerseRange> &ranges);
    // Whether the chapters of `ranges` that can't be shown now are going to come.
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
    // Gets every chapter of the service's readings again, and tries again after an error. ServiceList reports how
    // it went.
    Q_INVOKABLE void refreshService(const QString &serviceId);
    // The English Bibles that the key can use, or why there is no list. `done` doesn't run once `context` is gone,
    // or once the list is asked for again.
    void listBibles(QObject *context, ApiBibleClient::Done<visualis::ApiBibleList> done);
    // The key was saved or removed. Removing it deletes all the text.
    void keyChanged(bool removed);
    // A translation was removed, so its text is deleted.
    void removeBible(const QString &bibleId);

    // For tests: another address, and a shorter first wait after an error.
    void setBaseUrl(const QUrl &url) { m_baseUrl = url; }
    void setFirstWaitMs(int ms)
    {
        m_firstWaitMs = m_waitMs = ms;
        m_store.setRetryMs(ms);
    }

signals:
    void changed();

private:
    void closeLibrary();
    void openLibrary();
    void lookForNeeds();
    // The chapters that the readings among `items` show from API.Bible.
    QList<visualis::ChapterId> chaptersOf(const QList<visualis::ServiceItem> &items) const;
    // The chapters of `reference` in `abbrev`, when that comes from API.Bible.
    QList<visualis::ChapterId> chaptersOf(const QString &abbrev, const QString &reference) const;
    bool needed(const visualis::ChapterId &id) const;
    void enqueue(const QList<visualis::ChapterId> &ids, bool first = false);
    void fetchNext();
    // Hands over the key, reading it from the Keychain if that wasn't done yet. Without one, `key` is empty and
    // `why` says so. `done` doesn't run once `context` is gone.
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
    // Why chapters can't be fetched. Each is empty when that isn't wrong.
    QString m_stopped;                                // nothing can be: no key, or a bad one
    QString m_waitsAfter;                             // the last error, which a retry may cure
    QHash<QString, QString> m_notAllowed;             // by Bible: the key can't use it
    QHash<visualis::ChapterId, QString> m_unusable;   // the answer couldn't be read, so asking again wouldn't help
    QSet<visualis::ChapterId> m_refreshing;   // what "Refresh scripture" still waits for
    int m_refreshed = 0;
    int m_firstWaitMs = 30'000;
    int m_waitMs = m_firstWaitMs;
    QTimer m_wait;        // after an error
    QTimer m_look;        // gathers a burst of changes into one look at the services
    QTimer m_publish;     // gathers the chapters of a long queue, since each change renders the readings again
    QTimer m_hourly;      // text gets due and expires while the app runs
};

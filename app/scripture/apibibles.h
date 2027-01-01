#pragma once

#include "pco/keychaincalls.h"
#include "scripture/apibibleclient.h"
#include "scripture/apibibletext.h"
#include "scripture/biblekeys.h"
#include "service/service.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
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
    QString problem() const { return m_problem; }

    // Gets the chapters of `ranges` that aren't here, before any others. Does nothing for a translation that
    // doesn't come from API.Bible.
    void want(const QString &abbrev, const QList<visualis::VerseRange> &ranges);
    // Gets every chapter of the service's readings again, and tries again after an error. ServiceList reports how
    // it went.
    Q_INVOKABLE void refreshService(const QString &serviceId);
    // Hands over the key, reading it from the Keychain if that wasn't done yet. Without one, `key` is empty and
    // `problem` says why. `done` doesn't run once `context` is gone.
    using KeyDone = std::function<void(const QByteArray &key, const QString &problem)>;
    void withKey(QObject *context, KeyDone done);
    QUrl baseUrl() const { return m_baseUrl; }
    // The key was saved or removed. Removing it deletes all the text.
    void keyChanged(bool removed);
    // A translation was removed, so its text is deleted.
    void removeBible(const QString &bibleId);

    // For tests: another address, and a shorter first wait after an error.
    void setBaseUrl(const QUrl &url) { m_baseUrl = url; }
    void setFirstWaitMs(int ms)
    {
        m_firstWaitMs = m_waitMs = ms;
        m_saveAgain.setInterval(ms);
    }

signals:
    void changed();

private:
    void libraryChanged();
    void load();
    void loaded(const visualis::ApiBiblesFile &file);
    void lookForNeeds();
    // The chapters that the readings among `items` show from API.Bible.
    QList<visualis::ChapterId> chaptersOf(const QList<visualis::ServiceItem> &items) const;
    bool needed(const visualis::ChapterId &id) const;
    void enqueue(const QList<visualis::ChapterId> &ids, bool first = false);
    void fetchNext();
    void readKey();
    void answered(const visualis::ChapterId &id, const visualis::ApiBibleChapter &chapter, const ApiBibleError &error);
    void stop(const QString &why);
    void tryAgain();
    void keep(const visualis::ChapterId &id, const visualis::FetchedChapter &chapter);
    void publish();
    void save();
    void deleteOldText();
    void setProblem(const QString &problem);
    void reportRefresh();

    QPointer<SongLibrary> m_songs;
    QPointer<BibleLibrary> m_bibles;
    QPointer<ServiceList> m_services;
    const std::shared_ptr<const CredentialStore> m_store;
    QUrl m_baseUrl = ApiBibleClient::defaultBaseUrl();
    QNetworkAccessManager m_network;
    KeychainCalls m_keychain{this};

    // The open library's text. m_library changes with each library, so an answer for the one before is dropped.
    int m_library = 0;
    QString m_path;
    bool m_loaded = false;
    int m_loadTries = 0;
    visualis::FetchedChapters m_chapters;
    visualis::ApiBiblesChange m_unsaved;
    bool m_saving = false;

    std::optional<QByteArray> m_key;
    int m_keyUse = 0;   // changes when the key does, so a read of the old one is dropped
    struct KeyWaiter {
        QPointer<QObject> context;
        KeyDone done;
    };
    QList<KeyWaiter> m_keyWaiters;   // not empty while the key is being read
    bool m_fetchWaitsForKey = false;
    std::unique_ptr<ApiBibleClient> m_client;

    QList<visualis::ChapterId> m_queue;
    std::optional<visualis::ChapterId> m_inFlight;
    QSet<visualis::ChapterId> m_unusable;   // the answer couldn't be read, so asking again wouldn't help
    QSet<QString> m_notAllowed;             // the Bibles that the key can't use
    QSet<visualis::ChapterId> m_refreshing;   // what "Refresh scripture" still waits for
    int m_refreshed = 0;
    bool m_stopped = false;                 // no key, or a bad one
    QString m_problem;
    int m_firstWaitMs = 30'000;
    int m_waitMs = m_firstWaitMs;
    QTimer m_wait;        // after an error
    QTimer m_look;        // gathers a burst of changes into one look at the services
    QTimer m_publish;     // gathers the chapters of a long queue, since each change renders the readings again
    QTimer m_saveAgain;   // after a save that failed
    QTimer m_hourly;      // text gets due and expires while the app runs
    QThreadPool m_files;  // one thread, so that saves stay in order; quitting waits for it
};

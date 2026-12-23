#pragma once

#include "pco/credentialstore.h"
#include "pco/keychaincalls.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <chrono>
#include <memory>

class QJSEngine;
class QQmlEngine;

// The church's API keys for the Bible providers (Phase 4 spec section 2): ESV (Crossway), NLT
// (Tyndale) and API.Bible. Each key is one Keychain entry, never in the library, settings or
// logs. Every Keychain call runs on its own thread, in the order made, and every request is
// asynchronous, so neither can hold up the operator window.
//
// Keys are read only when asked (refresh(), testKey()): nothing touches the Keychain at startup.
class BibleKeys : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {id, name, site, hasKey, status} for each provider, in a fixed order.
    Q_PROPERTY(QVariantList providers READ providers NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    // The Keychain entry for a provider's key.
    using StoreFor = std::function<std::shared_ptr<const CredentialStore>(const QString &provider)>;
    // The app's Keychain entries are named kBibleServicePrefix followed by the provider id.
    static StoreFor keychainStores();

    explicit BibleKeys(StoreFor stores, QObject *parent = nullptr);
    ~BibleKeys() override;

    // QML's instance uses the app's Keychain entries.
    static BibleKeys *create(QQmlEngine *, QJSEngine *);

    QVariantList providers() const;
    bool busy() const { return m_pending > 0; }

    // Reads which providers have a key saved.
    Q_INVOKABLE void refresh();
    // Saves the key as typed, trimmed. Nothing is sent anywhere: Test key does that.
    Q_INVOKABLE void saveKey(const QString &provider, const QString &key);
    Q_INVOKABLE void removeKey(const QString &provider);
    // Asks the provider whether the saved key works, with one small request.
    Q_INVOKABLE void testKey(const QString &provider);

    // For tests: another address for a provider's API.
    void setBaseUrl(const QString &provider, const QUrl &url);
    // For tests: how long the destructor waits for the Keychain.
    void setKeychainQuitWait(std::chrono::milliseconds wait) { m_keychain.setQuitWait(wait); }

signals:
    void changed();
    void keySaved(const QString &provider, bool ok);
    void keyTested(const QString &provider, bool ok);

private:
    struct Provider {
        QString id;
        QString name;
        QString site;
        QUrl baseUrl;
        bool hasKey = false;
        QString status;
    };
    Provider *find(const QString &id);
    void setStatus(Provider &p, const QString &status);
    void send(const QString &provider, const QByteArray &key);
    // Wraps what to do with a Keychain call's result, so busy() is true until it's done.
    template<typename Done>
    auto whileBusy(Done done);

    StoreFor m_stores;
    QList<Provider> m_providers;
    QNetworkAccessManager m_network;
    int m_pending = 0;
    KeychainCalls m_keychain{this};
};

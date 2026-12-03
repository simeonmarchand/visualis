#include "scripture/biblekeys.h"

#include <QLoggingCategory>
#include <QNetworkReply>
#include <QUrlQuery>

Q_LOGGING_CATEGORY(lcBibleKeys, "visualis.bible.keys")

namespace {

constexpr char kAccount[] = "api-key";
constexpr int kTestTimeoutMs = 10000;

QString &qmlPrefix()
{
    static QString prefix = QString::fromLatin1(CredentialStore::kBibleServicePrefix);
    return prefix;
}

} // namespace

BibleKeys::StoreFor BibleKeys::keychainStores(const QString &servicePrefix)
{
    return [servicePrefix](const QString &provider) {
        return std::make_shared<const CredentialStore>(servicePrefix + provider, QString::fromLatin1(kAccount),
                                                       QStringLiteral("Visualis: %1 API key").arg(provider));
    };
}

BibleKeys *BibleKeys::create(QQmlEngine *, QJSEngine *)
{
    return new BibleKeys(keychainStores(qmlPrefix()));
}

void BibleKeys::setQmlServicePrefix(const QString &prefix)
{
    qmlPrefix() = prefix;
}

BibleKeys::BibleKeys(StoreFor stores, QObject *parent)
    : QObject(parent)
    , m_stores(std::move(stores))
    , m_providers{
          {"esv", "ESV (Crossway)", "https://api.esv.org", QUrl("https://api.esv.org"), false, {}},
          {"nlt", "NLT (Tyndale)", "https://api.nlt.to", QUrl("https://api.nlt.to"), false, {}},
          {"api-bible", "API.Bible", "https://scripture.api.bible", QUrl("https://api.scripture.api.bible"), false, {}},
      }
{
    m_keychain.setMaxThreadCount(1);
}

BibleKeys::~BibleKeys() = default;

QVariantList BibleKeys::providers() const
{
    QVariantList out;
    for (const Provider &p : m_providers)
        out << QVariantMap{{"id", p.id}, {"name", p.name}, {"site", p.site}, {"hasKey", p.hasKey}, {"status", p.status}};
    return out;
}

BibleKeys::Provider *BibleKeys::find(const QString &id)
{
    for (Provider &p : m_providers)
        if (p.id == id)
            return &p;
    return nullptr;
}

void BibleKeys::setStatus(Provider &p, const QString &status)
{
    p.status = status;
    emit changed();
}

void BibleKeys::setBaseUrl(const QString &provider, const QUrl &url)
{
    if (Provider *p = find(provider))
        p->baseUrl = url;
}

template<typename Work, typename Done>
void BibleKeys::onKeychain(const QString &provider, Work work, Done done)
{
    ++m_pending;
    emit changed();
    m_keychain.start([this, store = m_stores(provider), work, done] {
        auto result = work(*store);
        // Queued to this object: dropped if it's gone by then.
        QMetaObject::invokeMethod(this, [this, done, result] {
            --m_pending;
            done(result);
            emit changed();
        }, Qt::QueuedConnection);
    });
}

void BibleKeys::refresh()
{
    struct Loaded {
        bool hasKey = false;
        QString error;
    };
    for (const Provider &p : std::as_const(m_providers)) {
        onKeychain(p.id, [](const CredentialStore &s) {
            Loaded l;
            l.hasKey = s.loadSecret(&l.error).has_value();
            return l;
        }, [this, id = p.id](const Loaded &l) {
            Provider *p = find(id);
            p->hasKey = l.hasKey;
            if (!l.error.isEmpty())
                p->status = l.error;
        });
    }
}

void BibleKeys::saveKey(const QString &provider, const QString &key)
{
    Provider *p = find(provider);
    if (!p)
        return;
    const QByteArray secret = key.trimmed().toUtf8();
    if (secret.isEmpty()) {
        setStatus(*p, QStringLiteral("Enter the key first."));
        emit keySaved(provider, false);
        return;
    }
    if (!CredentialStore::isSupported()) {
        setStatus(*p, QStringLiteral("Saving keys isn't supported on this system yet."));
        emit keySaved(provider, false);
        return;
    }
    onKeychain(provider, [secret](const CredentialStore &s) { return s.saveSecret(secret); },
               [this, provider](const CredentialStore::Result &r) {
        Provider *p = find(provider);
        if (r.ok) {
            p->hasKey = true;
            p->status = QStringLiteral("Key saved in the Keychain.");
            qCInfo(lcBibleKeys).noquote() << provider << "key saved";
        } else {
            p->status = r.error;
        }
        emit keySaved(provider, r.ok);
    });
}

void BibleKeys::removeKey(const QString &provider)
{
    if (!find(provider))
        return;
    onKeychain(provider, [](const CredentialStore &s) { return s.remove(); },
               [this, provider](const CredentialStore::Result &r) {
        Provider *p = find(provider);
        if (r.ok) {
            p->hasKey = false;
            p->status = QStringLiteral("Key removed from the Keychain.");
            qCInfo(lcBibleKeys).noquote() << provider << "key removed";
        } else {
            p->status = r.error;
        }
    });
}

void BibleKeys::testKey(const QString &provider)
{
    if (!find(provider))
        return;
    struct Loaded {
        std::optional<QByteArray> key;
        QString error;
    };
    onKeychain(provider, [](const CredentialStore &s) {
        Loaded l;
        l.key = s.loadSecret(&l.error);
        return l;
    }, [this, provider](const Loaded &l) {
        Provider *p = find(provider);
        p->hasKey = l.key.has_value();
        if (!l.key) {
            p->status = l.error.isEmpty() ? QStringLiteral("No key saved.") : l.error;
            emit keyTested(provider, false);
            return;
        }
        p->status = QStringLiteral("Testing the key…");
        send(provider, *l.key);
    });
}

// One small request each provider answers only with a good key. The key goes in a header, or
// in the query where the provider asks for it there (NLT), and never into a message or log.
void BibleKeys::send(const QString &provider, const QByteArray &key)
{
    const Provider *p = find(provider);
    QUrl url = p->baseUrl;
    QNetworkRequest request;
    if (provider == QLatin1String("esv")) {
        url.setPath(QStringLiteral("/v3/passage/text/"));
        url.setQuery(QStringLiteral("q=John+11:35"));
        request.setRawHeader("Authorization", "Token " + key);
    } else if (provider == QLatin1String("nlt")) {
        url.setPath(QStringLiteral("/api/passages"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("ref"), QStringLiteral("John.11.35"));
        query.addQueryItem(QStringLiteral("key"), QString::fromUtf8(key));
        url.setQuery(query);
    } else {
        url.setPath(QStringLiteral("/v1/bibles"));
        request.setRawHeader("api-key", key);
    }
    request.setUrl(url);
    request.setTransferTimeout(kTestTimeoutMs);

    ++m_pending;
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, provider] {
        reply->deleteLater();
        --m_pending;
        Provider *p = find(provider);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool ok = false;
        // Messages are built here, never from errorString(): that names the URL, key and all.
        if (status >= 200 && status < 300) {
            ok = true;
            p->status = QStringLiteral("The key works.");
        } else if (status == 401 || status == 403) {
            p->status = QStringLiteral("%1 rejected the key.").arg(p->name);
        } else if (status > 0) {
            p->status = QStringLiteral("%1 answered with an error (HTTP %2); try again later.").arg(p->name).arg(status);
        } else {
            p->status = QStringLiteral("Couldn't reach %1. Check the internet connection.").arg(p->name);
        }
        qCInfo(lcBibleKeys).noquote() << provider << "key test:" << (ok ? "works" : "failed") << status;
        emit changed();
        emit keyTested(provider, ok);
    });
    emit changed();
}

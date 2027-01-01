#include "scripture/biblekeys.h"

#include <QLoggingCategory>
#include <QNetworkReply>

Q_LOGGING_CATEGORY(lcBibleKeys, "visualis.bible.keys")

namespace {

constexpr char kAccount[] = "api-key";
constexpr char kOldNlt[] = "nlt";   // not listed in providers()
constexpr int kTestTimeoutMs = 10000;

} // namespace

BibleKeys::StoreFor BibleKeys::keychainStores()
{
    return [](const QString &provider) {
        return std::make_shared<const CredentialStore>(QString::fromLatin1(CredentialStore::kBibleServicePrefix) + provider,
                                                       QString::fromLatin1(kAccount),
                                                       QStringLiteral("Visualis: %1 API key").arg(provider));
    };
}

BibleKeys *BibleKeys::create(QQmlEngine *, QJSEngine *)
{
    return new BibleKeys(keychainStores());
}

BibleKeys::BibleKeys(StoreFor stores, QObject *parent)
    : QObject(parent)
    , m_stores(std::move(stores))
    , m_providers{
          {"esv", "ESV (Crossway)", "https://api.esv.org",
           "Visualis can't get ESV text yet. Until it can, paste ESV passages into your readings.", QUrl("https://api.esv.org"), false, {}},
          {kApiBible, "API.Bible", "https://api.bible",
           "Gets CSB, NLT, NKJV and other translations for your readings. Choose up to 3 copyrighted ones on api.bible, "
           "then tick them here.", QUrl("https://rest.api.bible"), false, {}},
          {kOldNlt, "NLT (Tyndale)", {}, {}, {}, false, {}},
      }
{
}

BibleKeys::~BibleKeys() = default;

QVariantList BibleKeys::providers() const
{
    QVariantList out;
    for (const Provider &p : m_providers)
        if (p.id != QLatin1String(kOldNlt))
            out << QVariantMap{{"id", p.id}, {"name", p.name}, {"site", p.site}, {"about", p.about}, {"hasKey", p.hasKey},
                               {"status", p.status}, {"hasBibles", p.id == QLatin1String(kApiBible)}};
    return out;
}

bool BibleKeys::oldNltKey() const
{
    return find(QString::fromLatin1(kOldNlt))->hasKey;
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

void BibleKeys::beginBusy()
{
    ++m_pending;
    emit changed();
}

template<typename Done>
auto BibleKeys::endBusyAfter(Done done)
{
    return [this, done = std::move(done)](const auto &result) {
        --m_pending;
        done(result);
        emit changed();
    };
}

void BibleKeys::refresh()
{
    struct Loaded {
        bool hasKey = false;
        QString error;
    };
    for (const Provider &p : std::as_const(m_providers)) {
        beginBusy();
        m_keychain.read([store = m_stores(p.id)] {
            Loaded l;
            l.hasKey = store->loadSecret(&l.error).has_value();
            return l;
        }, endBusyAfter([this, id = p.id](const Loaded &l) {
            Provider *p = find(id);
            p->hasKey = l.hasKey;
            if (!l.error.isEmpty())
                p->status = l.error;
        }));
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
    beginBusy();
    m_keychain.write(QStringLiteral("save the %1 key").arg(provider),
                     [store = m_stores(provider), secret] { return store->saveSecret(secret); },
                     endBusyAfter([this, provider](const CredentialStore::Result &r) {
        Provider *p = find(provider);
        if (r.ok) {
            p->hasKey = true;
            p->status = QStringLiteral("Key saved in the Keychain.");
            qCInfo(lcBibleKeys).noquote() << provider << "key saved";
        } else {
            p->status = r.error;
        }
        emit keySaved(provider, r.ok);
    }));
}

void BibleKeys::removeKey(const QString &provider)
{
    if (!find(provider))
        return;
    beginBusy();
    m_keychain.write(QStringLiteral("remove the %1 key").arg(provider),
                     [store = m_stores(provider)] { return store->remove(); },
                     endBusyAfter([this, provider](const CredentialStore::Result &r) {
        Provider *p = find(provider);
        if (r.ok) {
            p->hasKey = false;
            p->status = QStringLiteral("Key removed from the Keychain.");
            qCInfo(lcBibleKeys).noquote() << provider << "key removed";
            emit keyRemoved(provider);
        } else {
            p->status = r.error;
        }
    }));
}

void BibleKeys::testKey(const QString &provider)
{
    if (!find(provider) || provider == QLatin1String(kOldNlt))
        return;
    struct Loaded {
        std::optional<QByteArray> key;
        QString error;
    };
    beginBusy();
    m_keychain.read([store = m_stores(provider)] {
        Loaded l;
        l.key = store->loadSecret(&l.error);
        return l;
    }, endBusyAfter([this, provider](const Loaded &l) {
        Provider *p = find(provider);
        p->hasKey = l.key.has_value();
        if (!l.key) {
            p->status = l.error.isEmpty() ? QStringLiteral("No key saved.") : l.error;
            emit keyTested(provider, false);
            return;
        }
        p->status = QStringLiteral("Testing the key…");
        send(provider, *l.key);
    }));
}

// One small request for each provider, which succeeds only with a valid key. The key goes in a header, and never
// into an address, a message or a log.
void BibleKeys::send(const QString &provider, const QByteArray &key)
{
    const Provider *p = find(provider);
    QUrl url = p->baseUrl;
    QNetworkRequest request;
    if (provider == QLatin1String("esv")) {
        url.setPath(QStringLiteral("/v3/passage/text/"));
        url.setQuery(QStringLiteral("q=John+11:35"));
        request.setRawHeader("Authorization", "Token " + key);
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

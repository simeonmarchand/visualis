#include "pco/credentialstore.h"
#include "scripture/biblekeys.h"

#include <QDirIterator>
#include <QLoggingCategory>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QtTest>

#include "heldcall.h"
#include "testkeychain.h"
#include "testsettings.h"

#include <mutex>

namespace {

// A stand-in for a provider's API on localhost: answers every request with `status` and keeps
// the last request's head, so a test can see where the key went.
class FakeProvider : public QObject
{
public:
    FakeProvider()
    {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = m_server.nextPendingConnection())
                connect(s, &QTcpSocket::readyRead, s, [this, s] {
                    m_request += s->readAll();
                    if (!m_request.contains("\r\n\r\n"))
                        return;
                    const QByteArray body = "{}";
                    s->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\n"
                             "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    s->disconnectFromHost();
                });
        });
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort())); }
    QByteArray request() const { return m_request; }

    int status = 200;

private:
    QTcpServer m_server;
    QByteArray m_request;
};

// A store that notes the thread each call runs on.
class RecordingStore : public CredentialStore
{
public:
    using CredentialStore::CredentialStore;
    Result saveSecret(const QByteArray &s) const override { note(); return CredentialStore::saveSecret(s); }
    std::optional<QByteArray> loadSecret(QString *e) const override { note(); return CredentialStore::loadSecret(e); }
    Result remove() const override { note(); return CredentialStore::remove(); }

    QList<QThread *> threads() const
    {
        std::lock_guard lock(m_mutex);
        return m_threads;
    }

private:
    void note() const
    {
        std::lock_guard lock(m_mutex);
        m_threads << QThread::currentThread();
    }
    mutable std::mutex m_mutex;
    mutable QList<QThread *> m_threads;
};

// A store whose read waits until the test releases it, as a real read waits while a Keychain
// dialog is open. It never reaches a Keychain.
class HeldKeyRead : public CredentialStore
{
public:
    explicit HeldKeyRead(std::shared_ptr<HeldCall> read) : CredentialStore("held"), m_read(std::move(read)) {}
    std::optional<QByteArray> loadSecret(QString *) const override
    {
        m_read->run();
        return std::nullopt;
    }

private:
    std::shared_ptr<HeldCall> m_read;
};

QVariantMap provider(const BibleKeys &keys, const QString &id)
{
    for (const QVariant &p : keys.providers())
        if (p.toMap().value("id").toString() == id)
            return p.toMap();
    return {};
}

const QString kKey = QStringLiteral("k3y-synthetic-0123456789");

} // namespace

class BibleKeysTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<BibleKeys> keys() { return std::make_unique<BibleKeys>(BibleKeys::keychainStores()); }

private slots:
    void initTestCase()
    {
        requireTestKeychain();   // cleanup() removes the app's own entries
        // On macOS the throwaway keychain is always usable, so a failed save fails the test
        // rather than skipping it.
        if (!CredentialStore::isSupported())
            QSKIP("no credential store on this system yet");
    }

    void cleanup()
    {
        for (const QString &id : {"esv", "nlt", "api-bible"})
            BibleKeys::keychainStores()(id)->remove();
        QSettings().clear();
    }

    void eachProviderHasItsOwnKeychainEntry()
    {
        QCOMPARE(BibleKeys::keychainStores()("esv")->service(), QStringLiteral("org.visualis.Visualis.bible.esv"));
        auto stores = BibleKeys::keychainStores();
        QVERIFY(stores("esv")->saveSecret("one").ok);
        QVERIFY(stores("nlt")->saveSecret("two").ok);
        QCOMPARE(*stores("esv")->loadSecret(), QByteArray("one"));
        QCOMPARE(*stores("nlt")->loadSecret(), QByteArray("two"));
        QVERIFY(!stores("api-bible")->loadSecret());
    }

    void theProvidersAreListedWithoutKeysUntilRead()
    {
        auto k = keys();
        QStringList ids;
        for (const QVariant &p : k->providers())
            ids << p.toMap().value("id").toString();
        QCOMPARE(ids, (QStringList{"esv", "api-bible"}));
        for (const QVariant &p : k->providers())
            QVERIFY(!p.toMap().value("about").toString().isEmpty());   // what the key does
        QCOMPARE(provider(*k, "esv").value("hasKey").toBool(), false);
    }

    void aSavedKeyIsThereAfterARestart()
    {
        {
            auto k = keys();
            QSignalSpy done(k.get(), &BibleKeys::keySaved);
            k->saveKey("esv", "  " + kKey + "\n");
            QTRY_COMPARE(done.size(), 1);
            QCOMPARE(done.first().value(1).toBool(), true);
            QVERIFY(provider(*k, "esv").value("hasKey").toBool());
        }
        QCOMPARE(*BibleKeys::keychainStores()("esv")->loadSecret(), kKey.toUtf8());   // trimmed
        auto k = keys();
        k->refresh();
        QTRY_VERIFY(provider(*k, "esv").value("hasKey").toBool());
        QVERIFY(!provider(*k, "api-bible").value("hasKey").toBool());
        QVERIFY(!k->oldNltKey());
    }

    void anEmptyKeyIsRefusedWithoutTouchingTheKeychain()
    {
        auto k = keys();
        QSignalSpy done(k.get(), &BibleKeys::keySaved);
        k->saveKey("esv", "   ");
        QCOMPARE(done.size(), 1);
        QCOMPARE(done.first().value(1).toBool(), false);
        QVERIFY(!provider(*k, "esv").value("status").toString().isEmpty());
        QVERIFY(!BibleKeys::keychainStores()("esv")->loadSecret());
    }

    void removingAKeyForgetsIt()
    {
        QVERIFY(BibleKeys::keychainStores()("api-bible")->saveSecret(kKey.toUtf8()).ok);
        auto k = keys();
        k->refresh();
        QTRY_VERIFY(provider(*k, "api-bible").value("hasKey").toBool());
        QSignalSpy removed(k.get(), &BibleKeys::keyRemoved);
        k->removeKey("api-bible");
        QTRY_VERIFY(!provider(*k, "api-bible").value("hasKey").toBool());
        QVERIFY(!BibleKeys::keychainStores()("api-bible")->loadSecret());
        QCOMPARE(removed.size(), 1);
        QCOMPARE(removed.first().value(0).toString(), "api-bible");
    }

    // Tyndale's own API closed on 2027-01-01 (#208). The app doesn't list or test its key, and can only remove it.
    void anOldNltKeyCanOnlyBeRemoved()
    {
        QVERIFY(BibleKeys::keychainStores()("nlt")->saveSecret(kKey.toUtf8()).ok);
        auto k = keys();
        QVERIFY(!k->oldNltKey());   // not read yet
        k->refresh();
        QTRY_VERIFY(k->oldNltKey());
        QVERIFY(provider(*k, "nlt").isEmpty());
        QTRY_VERIFY(!k->busy());
        k->testKey("nlt");
        QVERIFY(!k->busy());
        k->removeKey("nlt");
        QTRY_VERIFY(!k->oldNltKey());
        QVERIFY(!BibleKeys::keychainStores()("nlt")->loadSecret());
    }

    void testingSendsTheKeyTheWayEachProviderWantsIt_data()
    {
        QTest::addColumn<QString>("id");
        QTest::addColumn<QByteArray>("where");
        QTest::newRow("esv") << "esv" << QByteArray("authorization: Token ") + kKey.toUtf8();
        QTest::newRow("api-bible") << "api-bible" << QByteArray("api-key: ") + kKey.toUtf8();
    }

    void testingSendsTheKeyTheWayEachProviderWantsIt()
    {
        QFETCH(QString, id);
        QFETCH(QByteArray, where);
        QVERIFY(BibleKeys::keychainStores()(id)->saveSecret(kKey.toUtf8()).ok);
        FakeProvider server;
        auto k = keys();
        k->setBaseUrl(id, server.url());
        QSignalSpy tested(k.get(), &BibleKeys::keyTested);
        k->testKey(id);
        QTRY_COMPARE(tested.size(), 1);
        QCOMPARE(tested.first().value(0).toString(), id);
        QCOMPARE(tested.first().value(1).toBool(), true);
        QVERIFY2(server.request().toLower().contains(where.toLower()), server.request().constData());
        QVERIFY(provider(*k, id).value("status").toString().contains("works"));
    }

    void aRejectedKeyIsReportedWithoutShowingIt()
    {
        QVERIFY(BibleKeys::keychainStores()("api-bible")->saveSecret(kKey.toUtf8()).ok);
        FakeProvider server;
        server.status = 401;
        auto k = keys();
        k->setBaseUrl("api-bible", server.url());
        QSignalSpy tested(k.get(), &BibleKeys::keyTested);
        k->testKey("api-bible");
        QTRY_COMPARE(tested.size(), 1);
        QCOMPARE(tested.first().value(1).toBool(), false);
        const QString status = provider(*k, "api-bible").value("status").toString();
        QVERIFY2(status.contains("rejected"), qPrintable(status));
        QVERIFY(!status.contains(kKey));
    }

    void anUnreachableProviderIsReportedWithoutShowingTheKey()
    {
        QVERIFY(BibleKeys::keychainStores()("api-bible")->saveSecret(kKey.toUtf8()).ok);
        QTcpServer closed;
        closed.listen(QHostAddress::LocalHost);
        const QUrl url(QStringLiteral("http://127.0.0.1:%1").arg(closed.serverPort()));
        closed.close();
        auto k = keys();
        k->setBaseUrl("api-bible", url);
        QSignalSpy tested(k.get(), &BibleKeys::keyTested);
        k->testKey("api-bible");
        QTRY_COMPARE(tested.size(), 1);
        QCOMPARE(tested.first().value(1).toBool(), false);
        const QString status = provider(*k, "api-bible").value("status").toString();
        QVERIFY2(status.contains("reach"), qPrintable(status));
        QVERIFY(!status.contains(kKey));
    }

    void testingWithNoKeySavedSaysSo()
    {
        auto k = keys();
        QSignalSpy tested(k.get(), &BibleKeys::keyTested);
        k->testKey("esv");
        QTRY_COMPARE(tested.size(), 1);
        QCOMPARE(tested.first().value(1).toBool(), false);
        QVERIFY(provider(*k, "esv").value("status").toString().contains("No key"));
    }

    // #576: a Keychain dialog can block a read for as long as the dialog stays open.
    void quittingDoesntWaitForAKeychainDialog()
    {
        const auto held = std::make_shared<HeldCall>();
        const auto release = qScopeGuard([held] { held->release(); });
        auto k = std::make_unique<BibleKeys>([held](const QString &) { return std::make_shared<HeldKeyRead>(held); });
        k->testKey("esv");
        QVERIFY(held->waitUntilStarted());
        k.reset();
        QVERIFY(!held->ended());
    }

    void theKeyNeverReachesTheSettings()
    {
        auto k = keys();
        QSignalSpy done(k.get(), &BibleKeys::keySaved);
        k->saveKey("api-bible", kKey);
        QTRY_COMPARE(done.size(), 1);
        QSettings().sync();
        QDirIterator files(testSettingsDir(), QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            QFile f(files.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY2(!f.readAll().contains(kKey.toUtf8()), qPrintable(f.fileName()));
        }
    }

    // The Planning Center token already in the Keychain must still load: same service, same
    // account, whichever constructor wrote it.
    void thePlanningCenterEntryKeepsItsServiceAndAccount()
    {
        QCOMPARE(QString::fromLatin1(CredentialStore::kDefaultService),
                 QStringLiteral("org.visualis.Visualis.planning-center"));
        const QString service = QString::fromLatin1(CredentialStore::kDefaultService);
        const CredentialStore generic(service, "personal-access-token", "Visualis: Planning Center");
        QVERIFY(generic.save({"app-id", "secret"}).ok);
        const std::optional<visualis::PcoCredentials> loaded = CredentialStore(service).load();
        generic.remove();
        QVERIFY(loaded);
        QCOMPARE(loaded->appId, QStringLiteral("app-id"));
        QCOMPARE(loaded->secret, QStringLiteral("secret"));
    }

    void theKeyNeverReachesTheLogs()
    {
        static std::mutex mutex;
        static QStringList messages;
        messages.clear();
        const QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &m) {
            std::lock_guard lock(mutex);
            messages << m;
        });
        QLoggingCategory::setFilterRules(QStringLiteral("visualis.*=true"));   // debug and info too
        // Restored however the test ends, so a failure here doesn't swallow later tests' messages.
        const auto restore = qScopeGuard([previous] {
            qInstallMessageHandler(previous);
            QLoggingCategory::setFilterRules(QString());
        });

        FakeProvider works;
        FakeProvider rejects;
        rejects.status = 403;
        QTcpServer closed;
        closed.listen(QHostAddress::LocalHost);
        const QUrl unreachable(QStringLiteral("http://127.0.0.1:%1").arg(closed.serverPort()));
        closed.close();

        auto k = keys();
        QSignalSpy saved(k.get(), &BibleKeys::keySaved);
        QSignalSpy tested(k.get(), &BibleKeys::keyTested);
        k->saveKey("api-bible", kKey);
        QTRY_COMPARE(saved.size(), 1);
        int tests = 0;
        for (const QUrl &url : {works.url(), rejects.url(), unreachable}) {
            k->setBaseUrl("api-bible", url);
            k->testKey("api-bible");
            ++tests;
            QTRY_COMPARE(tested.size(), tests);
        }
        QCOMPARE(tested.at(0).value(1).toBool(), true);
        QCOMPARE(tested.at(1).value(1).toBool(), false);
        QCOMPARE(tested.at(2).value(1).toBool(), false);
        k->removeKey("api-bible");
        QTRY_VERIFY(!provider(*k, "api-bible").value("hasKey").toBool());

        std::lock_guard lock(mutex);
        QVERIFY(!messages.isEmpty());   // it did log
        for (const QString &m : std::as_const(messages))
            QVERIFY2(!m.contains(kKey), qPrintable(m));
    }

    void theKeychainIsOnlyUsedOffTheGuiThread()
    {
        auto store = std::make_shared<RecordingStore>(QString::fromLatin1(CredentialStore::kBibleServicePrefix) + "esv", "api-key", "Visualis test");
        FakeProvider server;
        BibleKeys k([store](const QString &) { return store; });
        k.setBaseUrl("esv", server.url());
        QSignalSpy saved(&k, &BibleKeys::keySaved);
        QSignalSpy tested(&k, &BibleKeys::keyTested);
        k.refresh();
        k.saveKey("esv", kKey);
        QTRY_COMPARE(saved.size(), 1);
        k.testKey("esv");
        QTRY_COMPARE(tested.size(), 1);
        k.removeKey("esv");
        QTRY_VERIFY(!provider(k, "esv").value("hasKey").toBool());
        QVERIFY(store->threads().size() >= 4);
        for (QThread *t : store->threads())
            QVERIFY(t != QCoreApplication::instance()->thread());
    }
};

QTEST_GUILESS_MAIN(BibleKeysTest)
#include "tst_biblekeys.moc"

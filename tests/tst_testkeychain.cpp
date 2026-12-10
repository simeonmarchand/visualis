#include "pco/credentialstore.h"

#include <QUuid>
#include <QtTest>

#include "testkeychain.h"
#include "testkeychainguard.h"

// #274: tests never show a Keychain dialog, and the sweep clears test Keychain entries left by
// cancelled runs. Each sweep test sweeps only its own `org.visualis.tests.sweep.<uuid>.` prefix,
// so it never removes another run's entries.
#define SKIP_WITHOUT_KEYCHAIN()                     \
    do {                                           \
        if (!m_skipReason.isEmpty())               \
            QSKIP(qPrintable(m_skipReason));       \
    } while (false)

class TestKeychainTest : public QObject
{
    Q_OBJECT

    QString m_prefix;
    QString m_skipReason;     // set when this machine has no usable Keychain
    QStringList m_services;   // every entry a test made, removed in cleanup()

    // A Keychain entry under `service`, removed again in cleanup().
    bool makeEntry(const QString &service)
    {
        m_services << service;
        return CredentialStore(service, "sweep", "Visualis test").saveSecret("x").ok;
    }

    static bool exists(const QString &service)
    {
        return CredentialStore(service, "sweep", "Visualis test").loadSecret().has_value();
    }

private slots:
    void initTestCase()
    {
        prepareTestKeychain();
        if (!CredentialStore::isSupported()) {
            m_skipReason = "no credential store on this system yet";
            return;
        }
        // Probes with the store's own guard off (the process-wide switch still stops any dialog),
        // so a guard that broke saving fails storesStillWorkWithPromptsOff instead of skipping it.
        CredentialStore::setUserPromptsAllowed(true);
        const CredentialStore probe("org.visualis.tests.sweep.probe." + QUuid::createUuid().toString(QUuid::WithoutBraces),
                                    "sweep", "Visualis test");
        const CredentialStore::Result r = probe.saveSecret("probe");
        probe.remove();
        CredentialStore::setUserPromptsAllowed(false);
        if (!r.ok)
            m_skipReason = "Keychain not usable here: " + r.error;
    }

    void init()
    {
        m_prefix = "org.visualis.tests.sweep." + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".";
    }

    void cleanup()
    {
        for (const QString &service : std::as_const(m_services))
            CredentialStore(service, "sweep", "Visualis test").remove();
        m_services.clear();
    }

    // A locked login Keychain can't be set up here without a dialog, so this checks the switch;
    // on a locked keychain it was measured to make the call fail at once (#274).
    void keychainDialogsAreOffBeforeAnyTestRuns()
    {
        QVERIFY(!keychainDialogsAllowed());
    }

    void storesStillWorkWithPromptsOff()
    {
        SKIP_WITHOUT_KEYCHAIN();
        QVERIFY(!CredentialStore::userPromptsAllowed());
        QVERIFY(makeEntry(m_prefix + "a"));
        QVERIFY(exists(m_prefix + "a"));
    }

    void removesEntriesUnderThePrefixModifiedBeforeTheCutoff()
    {
        SKIP_WITHOUT_KEYCHAIN();
        QVERIFY(makeEntry(m_prefix + "a"));
        QVERIFY(makeEntry(m_prefix + "b"));

        const KeychainSweep sweep = sweepTestKeychainEntries(m_prefix, QDateTime::currentDateTime().addSecs(60));

        QCOMPARE(sweep.errors, QStringList());
        QCOMPARE(sweep.removed, 2);
        QVERIFY(!exists(m_prefix + "a"));
        QVERIFY(!exists(m_prefix + "b"));
    }
};

QTEST_GUILESS_MAIN(TestKeychainTest)
#include "tst_testkeychain.moc"

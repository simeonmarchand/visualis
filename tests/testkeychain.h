#pragma once

#include "pco/planningcenter.h"
#include "scripture/biblekeys.h"

#include <QScopeGuard>
#include <QSemaphore>
#include <QUuid>
#include <QtTest>

// The entry that useTestKeychainEntry gave PlanningCenter in this process.
inline QString &testPlanningCenterService()
{
    static QString service;
    return service;
}

// Gives PlanningCenter and BibleKeys their own Keychain entries, separate from the app's, in
// tests that load the UI (#73). The throwaway keychain (testkeychainguard.h) already keeps every
// test off the login Keychain. Call this before loading any QML.
inline QString useTestKeychainEntry()
{
    const QString service = "org.visualis.tests.ui." + QUuid::createUuid().toString(QUuid::WithoutBraces);
    testPlanningCenterService() = service;
    PlanningCenter::setQmlStore(std::make_shared<CredentialStore>(service));
    BibleKeys::setQmlServicePrefix(service + ".bible.");
    return service;
}

// A Planning Center store whose reads wait until the test calls release(), like a Keychain
// read that a macOS access prompt delays (#284). Call release() before the PlanningCenter is
// destroyed, because its Keychain thread waits for the read to finish.
class GatedLoads : public CredentialStore
{
public:
    using CredentialStore::CredentialStore;
    std::optional<visualis::PcoCredentials> load(QString *error) const override
    {
        m_gate.acquire();
        m_gate.release();
        return CredentialStore::load(error);
    }
    void release()
    {
        if (m_gate.available() == 0)
            m_gate.release();
    }

private:
    mutable QSemaphore m_gate;
};

// Holds the startup Keychain read of the next PlanningCenter that QML creates until release(),
// in a test that called useTestKeychainEntry (#284). Create it before the engine creates the
// PlanningCenter, and destroy it before the engine is destroyed. Its destructor releases the
// read, removes any sign-in saved with saveSignIn(), and restores the usual store.
class HeldSignInCheck
{
public:
    HeldSignInCheck() { PlanningCenter::setQmlStore(m_store); }
    ~HeldSignInCheck()
    {
        m_store->release();
        CredentialStore(testPlanningCenterService()).remove();
        PlanningCenter::setQmlStore(std::make_shared<CredentialStore>(testPlanningCenterService()));
    }
    Q_DISABLE_COPY_MOVE(HeldSignInCheck)

    // Saves a sign-in for the held read to find. Returns false if the Keychain doesn't keep it.
    [[nodiscard]] bool saveSignIn()
    {
        return CredentialStore(testPlanningCenterService()).save({"an app id", "a secret"}).ok;
    }
    void release() { m_store->release(); }

private:
    std::shared_ptr<GatedLoads> m_store = std::make_shared<GatedLoads>(testPlanningCenterService());
};

// Skips the test where there's no Keychain to keep a Planning Center sign-in in. On macOS the
// throwaway keychain (testkeychainguard.h) is always usable, so a failed save fails the test
// rather than skipping it. It's a macro because QSKIP must run in the test function itself.
#define SKIP_UNLESS_KEYCHAIN_USABLE(pco)                                                         \
    do {                                                                                         \
        Q_UNUSED(pco);                                                                           \
        if (!CredentialStore::isSupported())                                                     \
            QSKIP("no Keychain on this system");                                                 \
    } while (false)

// Signs `pco` out when the returned guard goes, for a test that signs in: later tests share the
// Keychain entry and expect to be signed out. A sign-in that's slow to answer still saves once
// it does, so wait it out (the transfer gives up after 15 s) before signing out. Not QTRY: it
// gives up at once on a test that already failed.
[[nodiscard]] inline auto signOutAtEnd(PlanningCenter *pco)
{
    return qScopeGuard([pco] {
        const bool settled = QTest::qWaitFor([pco] { return !pco->busy(); }, 20000);
        pco->signOut();   // even if not settled: it runs after a stuck save, on the same thread
        QVERIFY(settled);
        QVERIFY(QTest::qWaitFor([pco] { return !pco->signedIn() && !pco->busy(); }));
    });
}

#pragma once

#include "pco/planningcenter.h"
#include "scripture/biblekeys.h"

#include <QScopeGuard>
#include <QSemaphore>
#include <QUuid>
#include <QtTest>

// Gives PlanningCenter and BibleKeys their own Keychain entries, separate from the app's, in
// tests that load the UI (#73). The throwaway keychain (testkeychainguard.h) already keeps every
// test off the login Keychain. Call this before loading any QML.
inline QString useTestKeychainEntry()
{
    const QString service = "org.visualis.tests.ui." + QUuid::createUuid().toString(QUuid::WithoutBraces);
    PlanningCenter::setQmlStore(std::make_shared<CredentialStore>(service));
    BibleKeys::setQmlServicePrefix(service + ".bible.");
    return service;
}

// A Planning Center store whose reads wait until the test calls release(), like a Keychain
// read held up by a macOS access prompt (#284). Release it before the PlanningCenter goes:
// its Keychain thread waits for the read to finish.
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
    void release() const
    {
        if (m_gate.available() == 0)
            m_gate.release();
    }

private:
    mutable QSemaphore m_gate;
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

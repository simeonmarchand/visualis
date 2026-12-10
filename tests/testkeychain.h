#pragma once

#include "pco/planningcenter.h"
#include "scripture/biblekeys.h"

#include <QScopeGuard>
#include <QUuid>
#include <QtTest>

// For tests that load the UI: its PlanningCenter and BibleKeys use throwaway Keychain entries,
// never the real ones (#73). Call before loading any QML.
inline QString useTestKeychainEntry()
{
    const QString service = "org.visualis.tests.ui." + QUuid::createUuid().toString(QUuid::WithoutBraces);
    PlanningCenter::setQmlStore(std::make_shared<CredentialStore>(service));
    BibleKeys::setQmlServicePrefix(service + ".bible.");
    return service;
}

// Skips the test if this machine can't keep a Planning Center sign-in: a CI machine may have no
// unlocked Keychain. Fails if the probe saves but can't be removed, as Sign out would then fail
// too. A macro, since QSKIP and QFAIL must run in the test function itself.
#define SKIP_UNLESS_KEYCHAIN_USABLE(pco)                                                         \
    do {                                                                                         \
        if (!CredentialStore::isSupported())                                                     \
            QSKIP("no Keychain on this system");                                                 \
        const CredentialStore probe_((pco).credentialService() + ".probe");                      \
        if (const auto r_ = probe_.save({"probe", "probe"}); !r_.ok)                              \
            QSKIP(qPrintable("Keychain not usable here: " + r_.error));                          \
        if (const auto r_ = probe_.remove(); !r_.ok)                                             \
            QFAIL(qPrintable("couldn't remove the Keychain probe: " + r_.error));                \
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

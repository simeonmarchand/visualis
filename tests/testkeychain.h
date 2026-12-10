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

// Why this machine can't keep a Planning Center sign-in, or empty if it can. A CI machine may
// have no unlocked Keychain: tests skip then rather than fail (QSKIP has to be in the test).
inline QString keychainUnusable(const PlanningCenter &pco)
{
    if (!CredentialStore::isSupported())
        return QStringLiteral("no Keychain on this system");
    const CredentialStore probe(pco.credentialService() + ".probe");
    if (const auto r = probe.save({"probe", "probe"}); !r.ok)
        return "Keychain not usable here: " + r.error;
    if (const auto r = probe.remove(); !r.ok)
        return "couldn't remove the Keychain probe: " + r.error;
    return {};
}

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

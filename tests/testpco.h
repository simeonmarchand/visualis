#pragma once

#include "pco/planningcenter.h"
#include "heldcall.h"
#include "testkeychain.h"

#include <QScopeGuard>
#include <QSemaphore>
#include <QtTest>

#include <memory>
#include <optional>

// A Planning Center store whose reads wait until the test calls release(), like a Keychain
// read that a macOS access prompt delays (#284). Then they read the test Keychain. Call release()
// before destroying the PlanningCenter. Otherwise the destructor abandons the read on its thread
// (#576), and the read may use the test Keychain during a later test.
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

// The same for a test that destroys the PlanningCenter during the read. This store never reaches a
// Keychain, so an abandoned read can't affect later tests.
class HeldLoads : public CredentialStore
{
public:
    explicit HeldLoads(std::shared_ptr<HeldCall> load) : CredentialStore("held"), m_load(std::move(load)) {}
    std::optional<visualis::PcoCredentials> load(QString *) const override
    {
        m_load->run();
        return std::nullopt;
    }

private:
    std::shared_ptr<HeldCall> m_load;
};

// Holds the startup Keychain read of the next PlanningCenter that QML creates until the test calls
// release() (#284). Create it before the engine creates the PlanningCenter, and destroy it before
// the engine is destroyed. Its destructor releases the read, removes any sign-in saved with
// saveSignIn(), and restores the app's own store.
class HeldSignInCheck
{
public:
    HeldSignInCheck()
    {
        requireTestKeychain();
        PlanningCenter::setQmlStore(m_store);
    }
    ~HeldSignInCheck()
    {
        m_store->release();
        CredentialStore(CredentialStore::kDefaultService).remove();
        PlanningCenter::setQmlStore(nullptr);
    }
    Q_DISABLE_COPY_MOVE(HeldSignInCheck)

    // Saves a sign-in for the held read to find. Returns false if the Keychain doesn't save it.
    [[nodiscard]] bool saveSignIn()
    {
        return CredentialStore(CredentialStore::kDefaultService).save({"an app id", "a secret"}).ok;
    }
    void release() { m_store->release(); }

private:
    std::shared_ptr<GatedLoads> m_store = std::make_shared<GatedLoads>(CredentialStore::kDefaultService);
};

// Signs `pco` out when the returned guard is destroyed. Use it in a test that signs in, because later
// tests share the Keychain entry and expect to be signed out. A slow sign-in request still saves the
// sign-in when its reply arrives, so wait for the reply before signing out. The transfer gives up
// after 15 seconds. This doesn't use QTRY, because QTRY gives up at once on a test that already failed.
[[nodiscard]] inline auto signOutAtEnd(PlanningCenter *pco)
{
    requireTestKeychain();
    return qScopeGuard([pco] {
        const bool settled = QTest::qWaitFor([pco] { return !pco->busy(); }, 20000);
        pco->signOut();   // even if not settled: it runs after a stuck save, on the same thread
        QVERIFY(settled);
        QVERIFY(QTest::qWaitFor([pco] { return !pco->signedIn() && !pco->busy(); }));
    });
}

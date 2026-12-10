#pragma once

#include "pco/pcoauth.h"

#include <QByteArray>
#include <QString>
#include <optional>

// Where secrets live: the macOS Keychain, never the library, settings, or logs (Phase 2
// acceptance, #52; Phase 4 spec section 2). One store is one Keychain entry: the Planning
// Center token, or one Bible provider's API key. Other platforms aren't supported yet.
//
// Calls can block (a Keychain prompt, a locked keychain), so keep them off the GUI thread.
// Virtual so tests can stand in a store that fails.
class CredentialStore
{
public:
    // Planning Center's entry. Never rename it: the token already stored would be lost.
    static constexpr char kDefaultService[] = "org.visualis.Visualis.planning-center";
    // A Bible provider's entry is this plus the provider, e.g. "org.visualis.Visualis.bible.esv".
    static constexpr char kBibleServicePrefix[] = "org.visualis.Visualis.bible.";

    // `service` names the Keychain entry; tests use their own so they never touch the real one.
    // This one holds Planning Center credentials.
    explicit CredentialStore(QString service);
    // Any secret: `label` is what Keychain Access shows.
    CredentialStore(QString service, QString account, QString label);
    virtual ~CredentialStore() = default;

    QString service() const { return m_service; }

    static bool isSupported();

    // Tests only (#274): every store in this process keeps its entries in the keychain file at
    // `path` instead of the login Keychain, so tests never leave entries there or ask to unlock
    // it. Call once, before any store is used; a second call fails. The app never calls this.
    static bool useKeychainFile(const QString &path, QString *error = nullptr);

    struct Result {
        bool ok = true;
        QString error;   // for the operator
    };

    // The entry's secret as bytes. Replaces whatever was stored; if it fails, what was stored stays.
    virtual Result saveSecret(const QByteArray &secret) const;
    // Nothing stored (or unreadable): nullopt, with `error` set only for a real failure.
    virtual std::optional<QByteArray> loadSecret(QString *error = nullptr) const;
    virtual Result remove() const;

    // Planning Center credentials, stored as JSON in the entry's secret.
    virtual Result save(const visualis::PcoCredentials &credentials) const;
    virtual std::optional<visualis::PcoCredentials> load(QString *error = nullptr) const;

private:
    QString m_service;
    QString m_account;
    QString m_label;
};

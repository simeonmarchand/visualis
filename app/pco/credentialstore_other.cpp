#include "pco/credentialstore.h"

// The OS keychain on Windows (Credential Manager) and Linux (Secret Service) comes when
// those platforms are taken on (D1). Until then nothing is stored, rather than storing it badly.
bool CredentialStore::isSupported()
{
    return false;
}

bool CredentialStore::useKeychainFile(const QString &, QString *error)
{
    if (error)
        *error = QStringLiteral("no keychain on this system");
    return false;
}

CredentialStore::Result CredentialStore::saveSecret(const QByteArray &) const
{
    return {false, QStringLiteral("Saving to the keychain isn't supported on this system yet.")};
}

std::optional<QByteArray> CredentialStore::loadSecret(QString *) const
{
    return std::nullopt;
}

CredentialStore::Result CredentialStore::remove() const
{
    return {};
}

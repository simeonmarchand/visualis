#include "pco/credentialstore.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <atomic>

using namespace visualis;

namespace {
std::atomic<bool> s_userPromptsAllowed{true};
}

void CredentialStore::setUserPromptsAllowed(bool allowed)
{
    s_userPromptsAllowed = allowed;
}

bool CredentialStore::userPromptsAllowed()
{
    return s_userPromptsAllowed;
}

CredentialStore::CredentialStore(QString service)
    : CredentialStore(std::move(service), QStringLiteral("personal-access-token"),
                      QStringLiteral("Visualis: Planning Center"))
{
}

CredentialStore::CredentialStore(QString service, QString account, QString label)
    : m_service(std::move(service))
    , m_account(std::move(account))
    , m_label(std::move(label))
{
}

CredentialStore::Result CredentialStore::save(const PcoCredentials &credentials) const
{
    return saveSecret(QJsonDocument(QJsonObject{{"appId", credentials.appId.trimmed()},
                                                {"secret", credentials.secret.trimmed()}})
                          .toJson(QJsonDocument::Compact));
}

std::optional<PcoCredentials> CredentialStore::load(QString *error) const
{
    const std::optional<QByteArray> data = loadSecret(error);
    if (!data)
        return std::nullopt;
    const QJsonObject o = QJsonDocument::fromJson(*data).object();
    PcoCredentials c{o.value("appId").toString(), o.value("secret").toString()};
    if (!c.isValid()) {
        if (error)
            *error = QStringLiteral("The saved Planning Center token is damaged; sign in again.");
        return std::nullopt;
    }
    return c;
}

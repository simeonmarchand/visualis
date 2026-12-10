#include "pco/credentialstore.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace {

QString message(OSStatus status)
{
    CFStringRef text = SecCopyErrorMessageString(status, nullptr);
    const QString s = text ? QString::fromCFString(text) : QStringLiteral("error %1").arg(status);
    if (text)
        CFRelease(text);
    return s;
}

// A base query for this entry; the caller owns the result.
CFMutableDictionaryRef query(const QString &service, const QString &account)
{
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    CFStringRef svc = service.toCFString();
    CFStringRef acct = account.toCFString();
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, svc);
    CFDictionarySetValue(q, kSecAttrAccount, acct);
    if (!CredentialStore::userPromptsAllowed()) {
        // Deprecated since macOS 11, and it doesn't stop the file-based login Keychain's unlock
        // dialog (#274): tests turn dialogs off for the whole process too, and this is a second guard.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        CFDictionarySetValue(q, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
#pragma clang diagnostic pop
    }
    CFRelease(svc);
    CFRelease(acct);
    return q;
}

} // namespace

bool CredentialStore::isSupported()
{
    return true;
}

CredentialStore::Result CredentialStore::saveSecret(const QByteArray &data) const
{
    CFMutableDictionaryRef attributes = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                                  &kCFTypeDictionaryValueCallBacks);
    CFDataRef value = CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(data.constData()), data.size());
    CFStringRef label = m_label.toCFString();
    CFDictionarySetValue(attributes, kSecValueData, value);
    CFDictionarySetValue(attributes, kSecAttrLabel, label);
    // Readable only on this Mac and only while it's unlocked; never synced to iCloud.
    CFDictionarySetValue(attributes, kSecAttrAccessible, kSecAttrAccessibleWhenUnlockedThisDeviceOnly);

    // Update in place rather than delete and add, so a failure never loses the working token.
    CFMutableDictionaryRef q = query(m_service, m_account);
    OSStatus status = SecItemUpdate(q, attributes);
    if (status == errSecItemNotFound) {
        CFDictionaryApplyFunction(attributes, [](const void *key, const void *v, void *target) {
            CFDictionarySetValue(static_cast<CFMutableDictionaryRef>(target), key, v);
        }, q);
        status = SecItemAdd(q, nullptr);
    }
    CFRelease(label);
    CFRelease(value);
    CFRelease(attributes);
    CFRelease(q);
    if (status != errSecSuccess)
        return {false, QStringLiteral("Couldn't save to the Keychain: %1").arg(message(status))};
    return {};
}

std::optional<QByteArray> CredentialStore::loadSecret(QString *error) const
{
    CFMutableDictionaryRef q = query(m_service, m_account);
    CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(q, kSecMatchLimit, kSecMatchLimitOne);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(q, &result);
    CFRelease(q);
    if (status == errSecItemNotFound)
        return std::nullopt;
    if (status != errSecSuccess || !result) {
        if (error)
            *error = QStringLiteral("Couldn't read the Keychain: %1").arg(message(status));
        return std::nullopt;
    }
    const QByteArray data = QByteArray::fromCFData(static_cast<CFDataRef>(result));
    CFRelease(result);
    return data;
}

CredentialStore::Result CredentialStore::remove() const
{
    CFMutableDictionaryRef q = query(m_service, m_account);
    const OSStatus status = SecItemDelete(q);
    CFRelease(q);
    if (status != errSecSuccess && status != errSecItemNotFound)
        return {false, QStringLiteral("Couldn't remove it from the Keychain: %1").arg(message(status))};
    return {};
}

#include "pco/credentialstore.h"

#include <QFile>

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include <atomic>

namespace {

// Set only by tests (useKeychainFile); null in the app, which uses the user's keychains.
std::atomic<SecKeychainRef> s_keychain{nullptr};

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
    if (const void *keychain = s_keychain.load()) {
        CFArrayRef searchList = CFArrayCreate(nullptr, &keychain, 1, &kCFTypeArrayCallBacks);
        CFDictionarySetValue(q, kSecMatchSearchList, searchList);
        CFRelease(searchList);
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

bool CredentialStore::useKeychainFile(const QString &path, QString *error)
{
    // SecKeychainOpen succeeds for a missing file and fails later, so check first.
    if (!QFile::exists(path)) {
        if (error)
            *error = QStringLiteral("no keychain at %1").arg(path);
        return false;
    }
    SecKeychainRef keychain = nullptr;
    // Deprecated since macOS 12 with nothing to replace it for keychain files; tests only.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const OSStatus status = SecKeychainOpen(path.toUtf8().constData(), &keychain);
#pragma clang diagnostic pop
    if (status != errSecSuccess) {
        if (error)
            *error = message(status);
        return false;
    }
    if (SecKeychainRef old = s_keychain.exchange(keychain))
        CFRelease(old);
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
        // A new entry goes to the given keychain; a search list is for finding entries.
        if (const void *keychain = s_keychain.load()) {
            CFDictionaryRemoveValue(q, kSecMatchSearchList);
            CFDictionarySetValue(q, kSecUseKeychain, keychain);
        }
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

#include "pco/credentialstore.h"

#include <QFile>

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace {

// Only tests set this, through useKeychainFile, before any store is used. In the app it stays
// null, and stores use the user's keychains.
SecKeychainRef s_keychain = nullptr;

QString message(OSStatus status)
{
    CFStringRef text = SecCopyErrorMessageString(status, nullptr);
    const QString s = text ? QString::fromCFString(text) : QStringLiteral("error %1").arg(status);
    if (text)
        CFRelease(text);
    return s;
}

// Finding an entry searches the keychains, and adding one puts it in a keychain.
enum class For { Find, Add };

// A base query for this entry; the caller owns the result.
CFMutableDictionaryRef query(const QString &service, const QString &account, For use = For::Find)
{
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    CFStringRef svc = service.toCFString();
    CFStringRef acct = account.toCFString();
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, svc);
    CFDictionarySetValue(q, kSecAttrAccount, acct);
    if (s_keychain && use == For::Add) {
        CFDictionarySetValue(q, kSecUseKeychain, s_keychain);
    } else if (s_keychain) {
        const void *keychains[] = {s_keychain};
        CFArrayRef searchList = CFArrayCreate(nullptr, keychains, 1, &kCFTypeArrayCallBacks);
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
    if (s_keychain) {
        if (error)
            *error = QStringLiteral("a keychain file is already set");
        return false;
    }
    // SecKeychainOpen succeeds for a missing file and fails later, so check first.
    if (!QFile::exists(path)) {
        if (error)
            *error = QStringLiteral("no keychain at %1").arg(path);
        return false;
    }
    // Apple deprecated this in macOS 12 and has no replacement for keychain files. Only tests run it.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const OSStatus status = SecKeychainOpen(path.toUtf8().constData(), &s_keychain);
#pragma clang diagnostic pop
    if (status != errSecSuccess) {
        s_keychain = nullptr;
        if (error)
            *error = message(status);
        return false;
    }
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
        CFMutableDictionaryRef add = query(m_service, m_account, For::Add);
        CFDictionaryApplyFunction(attributes, [](const void *key, const void *v, void *target) {
            CFDictionarySetValue(static_cast<CFMutableDictionaryRef>(target), key, v);
        }, add);
        status = SecItemAdd(add, nullptr);
        CFRelease(add);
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

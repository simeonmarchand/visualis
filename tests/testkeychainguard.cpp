#include "testkeychainguard.h"

#include <QCoreApplication>

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include <vector>

namespace {

QString message(OSStatus status)
{
    CFStringRef text = SecCopyErrorMessageString(status, nullptr);
    const QString s = text ? QString::fromCFString(text) : QStringLiteral("error %1").arg(status);
    if (text)
        CFRelease(text);
    return s;
}

CFMutableDictionaryRef genericPasswordQuery()
{
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    // A second guard behind the process-wide switch below; on its own it doesn't stop the unlock
    // dialog. Deprecated since macOS 11.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    CFDictionarySetValue(q, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
#pragma clang diagnostic pop
    return q;
}

QString stringAttribute(CFDictionaryRef item, CFStringRef key)
{
    const void *value = CFDictionaryGetValue(item, key);
    if (!value || CFGetTypeID(value) != CFStringGetTypeID())
        return {};
    return QString::fromCFString(static_cast<CFStringRef>(value));
}

struct Entry {
    QString service;
    QString account;
};

// Runs in QCoreApplication's constructor, before any test touches the Keychain.
void turnOffKeychainDialogs()
{
    // Deprecated since macOS 10.10, but it still works, and it's the only switch measured to stop
    // the file-based login Keychain's unlock dialog: kSecUseAuthenticationUIFail didn't (#274).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const OSStatus status = SecKeychainSetUserInteractionAllowed(false);
#pragma clang diagnostic pop
    if (status != errSecSuccess)
        qFatal("test Keychain guard: couldn't turn off Keychain dialogs: %s", qPrintable(message(status)));
}

} // namespace

bool keychainDialogsAllowed()
{
    Boolean allowed = true;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    SecKeychainGetUserInteractionAllowed(&allowed);
#pragma clang diagnostic pop
    return allowed;
}

KeychainSweep sweepTestKeychainEntries(const QString &prefix, const QDateTime &modifiedBefore)
{
    KeychainSweep sweep;
    if (!prefix.startsWith(QLatin1String(kTestServicePrefix))) {
        sweep.errors << QStringLiteral("refused to sweep \"%1\": not a test prefix").arg(prefix);
        return sweep;
    }

    // SecItemDelete can't match a prefix, so list every generic password's attributes (never
    // its secret) and pick the test entries out.
    CFMutableDictionaryRef q = genericPasswordQuery();
    CFDictionarySetValue(q, kSecReturnAttributes, kCFBooleanTrue);
    CFDictionarySetValue(q, kSecMatchLimit, kSecMatchLimitAll);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(q, &result);
    CFRelease(q);
    if (status == errSecItemNotFound)
        return sweep;
    if (status != errSecSuccess || !result) {
        sweep.errors << QStringLiteral("couldn't list Keychain entries: %1").arg(message(status));
        return sweep;
    }

    std::vector<Entry> stale;
    const auto items = static_cast<CFArrayRef>(result);
    for (CFIndex i = 0; i < CFArrayGetCount(items); ++i) {
        const auto item = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(items, i));
        const QString service = stringAttribute(item, kSecAttrService);
        if (!service.startsWith(prefix))
            continue;
        const void *modified = CFDictionaryGetValue(item, kSecAttrModificationDate);
        if (!modified || CFGetTypeID(modified) != CFDateGetTypeID()
            || QDateTime::fromCFDate(static_cast<CFDateRef>(modified)) >= modifiedBefore)
            continue;
        stale.push_back({service, stringAttribute(item, kSecAttrAccount)});
    }
    CFRelease(result);

    for (const Entry &entry : stale) {
        CFMutableDictionaryRef del = genericPasswordQuery();
        CFStringRef service = entry.service.toCFString();
        CFDictionarySetValue(del, kSecAttrService, service);
        CFRelease(service);
        if (!entry.account.isEmpty()) {
            CFStringRef account = entry.account.toCFString();
            CFDictionarySetValue(del, kSecAttrAccount, account);
            CFRelease(account);
        }
        const OSStatus deleted = SecItemDelete(del);
        CFRelease(del);
        if (deleted == errSecSuccess)
            ++sweep.removed;
        else if (deleted != errSecItemNotFound)   // another run's sweep got there first
            sweep.errors << QStringLiteral("left %1: %2").arg(entry.service, message(deleted));
    }
    return sweep;
}

Q_COREAPP_STARTUP_FUNCTION(turnOffKeychainDialogs)

#else

// No Keychain here (CredentialStore::isSupported() is false), so nothing to prompt or sweep.
bool keychainDialogsAllowed()
{
    return false;
}

KeychainSweep sweepTestKeychainEntries(const QString &, const QDateTime &)
{
    return {};
}

#endif

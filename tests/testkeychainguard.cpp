#include "testkeychainguard.h"

#include "pco/credentialstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>

namespace {
constexpr char kFolderPrefix[] = "visualis-test-keychain-";
}

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include <climits>

// The SecKeychain calls here are deprecated (since macOS 10.10 to 12) but still work, and nothing
// newer covers them: SecKeychainSetUserInteractionAllowed is the only switch measured to stop the
// login Keychain's unlock dialog (kSecUseAuthenticationUIFail didn't, #274), and file keychains
// have no other API.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

namespace {

QString message(OSStatus status)
{
    CFStringRef text = SecCopyErrorMessageString(status, nullptr);
    const QString s = text ? QString::fromCFString(text) : QStringLiteral("error %1").arg(status);
    if (text)
        CFRelease(text);
    return s;
}

QTemporaryDir &keychainDir()
{
    static QTemporaryDir dir(QDir::tempPath() + "/" + kFolderPrefix + "XXXXXX");   // removed at exit
    return dir;
}

SecKeychainRef s_keychain = nullptr;

void deleteTestKeychain()
{
    if (!s_keychain)
        return;
    SecKeychainDelete(s_keychain);
    CFRelease(s_keychain);
    s_keychain = nullptr;
}

// Runs in QCoreApplication's constructor, before any test touches the Keychain.
void guardKeychain()
{
    if (const OSStatus status = SecKeychainSetUserInteractionAllowed(false); status != errSecSuccess)
        qFatal("test Keychain: couldn't turn off Keychain dialogs: %s", qPrintable(message(status)));

    // Only those over an hour old: a younger one may belong to a test running now. No test
    // binary runs that long.
    removeStaleTestKeychains(QDir::tempPath(), QDateTime::currentDateTime().addSecs(-60 * 60));
    // A new folder per process, so no stale keychain can share the name and concurrent runs
    // (ctest -j, other worktrees) never share a keychain.
    if (!keychainDir().isValid())
        qFatal("test Keychain: no temp folder: %s", qPrintable(keychainDir().errorString()));
    const QByteArray path = testKeychainPath().toUtf8();
    static constexpr char kPassword[] = "visualis-tests";
    // SecKeychainCreate leaves the user's keychain list alone; every store query names this keychain.
    if (const OSStatus status = SecKeychainCreate(path.constData(), sizeof kPassword - 1, kPassword, false,
                                                  nullptr, &s_keychain);
        status != errSecSuccess)
        qFatal("test Keychain: couldn't create %s: %s", path.constData(), qPrintable(message(status)));
    SecKeychainSettings settings{SEC_KEYCHAIN_SETTINGS_VERS1, false, false, INT_MAX};   // never locks
    if (const OSStatus status = SecKeychainSetSettings(s_keychain, &settings); status != errSecSuccess)
        qFatal("test Keychain: couldn't keep it unlocked: %s", qPrintable(message(status)));
    qAddPostRoutine(deleteTestKeychain);

    if (QString error; !CredentialStore::useKeychainFile(testKeychainPath(), &error))
        qFatal("test Keychain: the stores can't use it: %s", qPrintable(error));
}

} // namespace

bool keychainDialogsAllowed()
{
    Boolean allowed = true;
    SecKeychainGetUserInteractionAllowed(&allowed);
    return allowed;
}

bool testKeychainHasEntry(const QString &service)
{
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    CFStringRef svc = service.toCFString();
    const void *keychains[] = {s_keychain};
    CFArrayRef searchList = CFArrayCreate(nullptr, keychains, 1, &kCFTypeArrayCallBacks);
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, svc);
    CFDictionarySetValue(q, kSecMatchSearchList, searchList);
    CFDictionarySetValue(q, kSecReturnAttributes, kCFBooleanTrue);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(q, &result);
    if (result)
        CFRelease(result);
    CFRelease(searchList);
    CFRelease(svc);
    CFRelease(q);
    return status == errSecSuccess;
}

Q_COREAPP_STARTUP_FUNCTION(guardKeychain)

#pragma clang diagnostic pop

#else

// No Keychain here (CredentialStore::isSupported() is false), so nothing to guard.
bool keychainDialogsAllowed()
{
    return false;
}

bool testKeychainHasEntry(const QString &)
{
    return false;
}

#endif

void removeStaleTestKeychains(const QString &folder, const QDateTime &cutoff)
{
    const QFileInfoList dirs = QDir(folder).entryInfoList({QString(kFolderPrefix) + '*'}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : dirs) {
        if (dir.lastModified() < cutoff)
            QDir(dir.filePath()).removeRecursively();
    }
}

QString testKeychainPath()
{
#ifdef Q_OS_MACOS
    return keychainDir().filePath("tests.keychain");
#else
    return {};
#endif
}

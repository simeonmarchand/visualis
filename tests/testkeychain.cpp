#include "testkeychain.h"

#include "pco/credentialstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

namespace {
constexpr char kFolderPrefix[] = "visualis-test-keychain-";
}

#ifdef Q_OS_MACOS
#include <Security/Security.h>

#include <climits>

namespace {

QTemporaryDir &keychainDir()
{
    // This folder is removed at exit along with the keychain in it. This process never added the
    // keychain to the user's keychain list, so deleting the file is the only cleanup it needs.
    static QTemporaryDir dir(QDir::tempPath() + "/" + kFolderPrefix + "XXXXXX");
    return dir;
}

// Apple deprecated the SecKeychain calls here between macOS 10.10 and 12. They still work, and
// no newer API replaces them. SecKeychainSetUserInteractionAllowed is the only switch that
// stopped a file keychain's unlock dialog when we measured for #274. kSecUseAuthenticationUIFail
// didn't stop it. File keychains have no other API.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

// Runs in QCoreApplication's constructor, before any test touches the Keychain.
void guardKeychain()
{
    // Qt runs startup functions again for each QCoreApplication a test creates.
    static bool done = false;
    if (done)
        return;
    done = true;

    if (const OSStatus status = SecKeychainSetUserInteractionAllowed(false); status != errSecSuccess)
        qFatal("test Keychain: couldn't turn off Keychain dialogs (OSStatus %d)", int(status));

    // Removes only folders over an hour old, since a younger one may belong to a test running
    // now. No test binary runs for an hour.
    removeStaleTestKeychains(QDir::tempPath(), QDateTime::currentDateTime().addSecs(-60 * 60));
    // Each process makes a new folder, so a stale keychain can't share its name. Concurrent
    // runs, such as ctest -j or tests in other worktrees, never share a keychain either.
    if (!keychainDir().isValid())
        qFatal("test Keychain: no temp folder: %s", qPrintable(keychainDir().errorString()));
    const QByteArray path = testKeychainPath().toUtf8();
    static constexpr char kPassword[] = "visualis-tests";
    SecKeychainRef keychain = nullptr;
    // SecKeychainCreate leaves the user's keychain list alone, and every store query names this
    // keychain.
    if (const OSStatus status = SecKeychainCreate(path.constData(), sizeof kPassword - 1, kPassword, false,
                                                  nullptr, &keychain);
        status != errSecSuccess)
        qFatal("test Keychain: couldn't create %s (OSStatus %d)", path.constData(), int(status));
    SecKeychainSettings settings{SEC_KEYCHAIN_SETTINGS_VERS1, false, false, INT_MAX};   // never locks
    const OSStatus status = SecKeychainSetSettings(keychain, &settings);
    CFRelease(keychain);
    if (status != errSecSuccess)
        qFatal("test Keychain: couldn't keep it unlocked (OSStatus %d)", int(status));

    if (QString error; !CredentialStore::useKeychainFile(testKeychainPath(), &error))
        qFatal("test Keychain: the stores can't use it: %s", qPrintable(error));
}

#pragma clang diagnostic pop

} // namespace

Q_COREAPP_STARTUP_FUNCTION(guardKeychain)

#else

namespace {

// A new backend needs its own throwaway store here before tests may use it.
void refuseRealKeychain()
{
    if (CredentialStore::isSupported())
        qFatal("test Keychain: this system's store has no throwaway copy for tests yet");
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(refuseRealKeychain)

#endif

QString testKeychainPath()
{
#ifdef Q_OS_MACOS
    return keychainDir().filePath("tests.keychain");
#else
    return {};
#endif
}

void requireTestKeychain()
{
#ifdef Q_OS_MACOS
    if (!QFile::exists(testKeychainPath()))
        qFatal("test Keychain: no throwaway keychain at %s", qPrintable(testKeychainPath()));
#endif
}

void removeStaleTestKeychains(const QString &folder, const QDateTime &cutoff)
{
    const QFileInfoList dirs = QDir(folder).entryInfoList({QString(kFolderPrefix) + '*'}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : dirs) {
        // A link would send removeRecursively into the folder it points at.
        if (!dir.isSymLink() && dir.lastModified() < cutoff)
            QDir(dir.filePath()).removeRecursively();
    }
}

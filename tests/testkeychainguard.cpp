#include "testkeychainguard.h"

#include "pco/credentialstore.h"

#include <QCoreApplication>
#include <QDir>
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
    // Removed at exit with the keychain in it. The keychain was never added to the user's
    // keychain list, so deleting the file is all the cleanup it needs.
    static QTemporaryDir dir(QDir::tempPath() + "/" + kFolderPrefix + "XXXXXX");
    return dir;
}

// The SecKeychain calls here are deprecated (since macOS 10.10 to 12) but still work, and nothing
// newer covers them: SecKeychainSetUserInteractionAllowed is the only switch measured to stop the
// login Keychain's unlock dialog (kSecUseAuthenticationUIFail didn't, #274), and file keychains
// have no other API.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

// Runs in QCoreApplication's constructor, before any test touches the Keychain.
void guardKeychain()
{
    if (const OSStatus status = SecKeychainSetUserInteractionAllowed(false); status != errSecSuccess)
        qFatal("test Keychain: couldn't turn off Keychain dialogs (OSStatus %d)", int(status));

    // Only those over an hour old: a younger one may belong to a test running now. No test
    // binary runs that long.
    removeStaleTestKeychains(QDir::tempPath(), QDateTime::currentDateTime().addSecs(-60 * 60));
    // A new folder per process, so no stale keychain can share the name and concurrent runs
    // (ctest -j, other worktrees) never share a keychain.
    if (!keychainDir().isValid())
        qFatal("test Keychain: no temp folder: %s", qPrintable(keychainDir().errorString()));
    const QByteArray path = testKeychainPath().toUtf8();
    static constexpr char kPassword[] = "visualis-tests";
    SecKeychainRef keychain = nullptr;
    // SecKeychainCreate leaves the user's keychain list alone; every store query names this keychain.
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

#endif

QString testKeychainPath()
{
#ifdef Q_OS_MACOS
    return keychainDir().filePath("tests.keychain");
#else
    return {};
#endif
}

void removeStaleTestKeychains(const QString &folder, const QDateTime &cutoff)
{
    const QFileInfoList dirs = QDir(folder).entryInfoList({QString(kFolderPrefix) + '*'}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : dirs) {
        if (dir.lastModified() < cutoff)
            QDir(dir.filePath()).removeRecursively();
    }
}

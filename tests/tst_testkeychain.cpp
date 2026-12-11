#include "pco/credentialstore.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

#include "testkeychain.h"

#ifdef Q_OS_MACOS
#include <Security/Security.h>
#endif

namespace {

// These helpers don't use CredentialStore, so the checks show where entries went. They use the
// deprecated SecKeychain calls, as testkeychain.cpp does.
#ifdef Q_OS_MACOS
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

bool keychainDialogsAllowed()
{
    Boolean allowed = true;
    SecKeychainGetUserInteractionAllowed(&allowed);
    return allowed;
}

// Returns whether the throwaway keychain holds an entry for `service`. It reads only attributes.
bool throwawayKeychainHasEntry(const QString &service)
{
    SecKeychainRef keychain = nullptr;
    if (SecKeychainOpen(testKeychainPath().toUtf8().constData(), &keychain) != errSecSuccess)
        return false;
    const void *keychains[] = {keychain};
    CFArrayRef searchList = CFArrayCreate(nullptr, keychains, 1, &kCFTypeArrayCallBacks);
    CFStringRef svc = service.toCFString();
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, svc);
    CFDictionarySetValue(q, kSecMatchSearchList, searchList);
    CFDictionarySetValue(q, kSecReturnAttributes, kCFBooleanTrue);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(q, &result);
    if (result)
        CFRelease(result);
    CFRelease(q);
    CFRelease(svc);
    CFRelease(searchList);
    CFRelease(keychain);
    return status == errSecSuccess;
}

#pragma clang diagnostic pop
#else
// initTestCase skips where there's no Keychain, so this is never reached.
bool keychainDialogsAllowed() { return false; }
bool throwawayKeychainHasEntry(const QString &) { return false; }
#endif

} // namespace

// Tests keep their Keychain entries in a throwaway keychain file, never the login Keychain, and
// never show a Keychain dialog (#274).
class TestKeychainTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
    }

    // Setting up a locked keychain here could show a dialog, so this test checks that Keychain
    // dialogs are off. With dialogs off, a call to a locked keychain failed at once when we
    // measured for #274.
    void keychainDialogsAreOffBeforeAnyTestRuns()
    {
        QVERIFY(!keychainDialogsAllowed());
    }

    void storesKeepEntriesInTheThrowawayKeychain()
    {
        // Unlike the other tests, this one stays off the app's entry names: it's the test that
        // runs when the guard is broken, and then its writes would land in the login Keychain.
        const QString service = "org.visualis.tests.guard." + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const CredentialStore store(service, "guard", "Visualis test");

        const CredentialStore::Result saved = store.saveSecret("first");
        QVERIFY2(saved.ok, qPrintable(saved.error));
        QVERIFY(throwawayKeychainHasEntry(service));
        QVERIFY(store.saveSecret("second").ok);   // the update path
        QCOMPARE(store.loadSecret(), QByteArray("second"));

        QVERIFY(store.remove().ok);
        QVERIFY(!throwawayKeychainHasEntry(service));
        QVERIFY(!store.loadSecret());
    }

    // Stores already in use would keep a released keychain, so the guard calls useKeychainFile
    // only once, at startup.
    void theKeychainCanBeChosenOnlyOnce()
    {
        QString error;
        QVERIFY(!CredentialStore::useKeychainFile(testKeychainPath(), &error));
        QVERIFY2(error.contains("already"), qPrintable(error));
    }

    void theThrowawayKeychainStaysOutOfTheUsersKeychainList()
    {
        QVERIFY(QFile::exists(testKeychainPath()));
        QProcess security;
        security.start("security", {"list-keychains", "-d", "user"});
        QVERIFY(security.waitForFinished());
        const QString list = QString::fromUtf8(security.readAllStandardOutput());
        QVERIFY2(list.contains("login.keychain"), qPrintable(list));   // read the real list
        QVERIFY2(!list.contains(QFileInfo(testKeychainPath()).fileName()), qPrintable(list));
    }

    void removesThrowawayKeychainsOfKilledRunsOnly()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QDir folder(temp.path());
        for (const QString &name : {"visualis-test-keychain-aB12cD", "visualis-test-keychain-Zz99yY", "tst_other-aB12cD"}) {
            QVERIFY(folder.mkdir(name));
            QFile file(folder.filePath(name + "/tests.keychain"));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QFile plain(folder.filePath("visualis-test-keychain-file"));
        QVERIFY(plain.open(QIODevice::WriteOnly));
        plain.close();

        // This one changed within the hour, so it may belong to a test that's running now.
        removeStaleTestKeychains(temp.path(), QDateTime::currentDateTime().addSecs(-60 * 60));
        QVERIFY(folder.exists("visualis-test-keychain-aB12cD"));

        removeStaleTestKeychains(temp.path(), QDateTime::currentDateTime().addSecs(60));
        QVERIFY(!folder.exists("visualis-test-keychain-aB12cD"));
        QVERIFY(!folder.exists("visualis-test-keychain-Zz99yY"));
        QVERIFY(folder.exists("tst_other-aB12cD/tests.keychain"));
        QVERIFY(folder.exists("visualis-test-keychain-file"));   // only folders
    }

    // A link named like a throwaway folder must not make the cleanup empty the folder it points at.
    void leavesSymlinkedFoldersAndTheirTargetsAlone()
    {
        QTemporaryDir temp;
        QTemporaryDir target;
        QVERIFY(temp.isValid());
        QVERIFY(target.isValid());
        QFile precious(target.filePath("precious.txt"));
        QVERIFY(precious.open(QIODevice::WriteOnly));
        precious.close();
        const QString link = temp.filePath("visualis-test-keychain-link");
        QVERIFY(QFile::link(target.path(), link));

        removeStaleTestKeychains(temp.path(), QDateTime::currentDateTime().addSecs(60));
        QVERIFY(QFile::exists(precious.fileName()));
        QVERIFY(QFileInfo(link).isSymLink());
    }
};

QTEST_GUILESS_MAIN(TestKeychainTest)
#include "tst_testkeychain.moc"

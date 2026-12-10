#include "pco/credentialstore.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

#include "testkeychainguard.h"

#ifdef Q_OS_MACOS
#include <Security/Security.h>
#endif

namespace {

// Independent of CredentialStore, so the checks show where entries really went. Deprecated
// SecKeychain calls, as in testkeychainguard.cpp.
#ifdef Q_OS_MACOS
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

bool keychainDialogsAllowed()
{
    Boolean allowed = true;
    SecKeychainGetUserInteractionAllowed(&allowed);
    return allowed;
}

// Whether the throwaway keychain holds an entry for `service`. Reads attributes only.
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
// Never reached: initTestCase skips where there's no Keychain.
bool keychainDialogsAllowed() { return false; }
bool throwawayKeychainHasEntry(const QString &) { return false; }
#endif

} // namespace

// #274: tests keep their Keychain entries in a throwaway keychain file, never the login Keychain,
// and never show a Keychain dialog.
class TestKeychainTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
    }

    // A locked keychain can't be set up here without risking a dialog, so this checks the
    // switch; with it off, a call to a locked keychain was measured to fail at once (#274).
    void keychainDialogsAreOffBeforeAnyTestRuns()
    {
        QVERIFY(!keychainDialogsAllowed());
    }

    void storesKeepEntriesInTheThrowawayKeychain()
    {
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

    // Stores already in use would keep a released keychain; the guard calls it once, at startup.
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

        // Changed within the hour: may belong to a test that's running now.
        removeStaleTestKeychains(temp.path(), QDateTime::currentDateTime().addSecs(-60 * 60));
        QVERIFY(folder.exists("visualis-test-keychain-aB12cD"));

        removeStaleTestKeychains(temp.path(), QDateTime::currentDateTime().addSecs(60));
        QVERIFY(!folder.exists("visualis-test-keychain-aB12cD"));
        QVERIFY(!folder.exists("visualis-test-keychain-Zz99yY"));
        QVERIFY(folder.exists("tst_other-aB12cD/tests.keychain"));
        QVERIFY(folder.exists("visualis-test-keychain-file"));   // only folders
    }
};

QTEST_GUILESS_MAIN(TestKeychainTest)
#include "tst_testkeychainguard.moc"

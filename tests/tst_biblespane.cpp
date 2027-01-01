#include "fakeapibible.h"
#include "installablebible.h"
#include "menuhelpers.h"
#include "operatorharness.h"
#include "syntheticdeck.h"
#include "testbibles.h"
#include "testkeychain.h"

#include "pco/credentialstore.h"
#include "scripture/apibiblechooser.h"
#include "scripture/apibibles.h"
#include "scripture/bibleinstaller.h"
#include "scripture/biblekeys.h"
#include "scripture/biblelibrary.h"
#include "scripture/installedbibles.h"

#include <QDesktopServices>
#include <QScopeGuard>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;
using Status = BibleInstaller::Status;

// Tests Settings > Bibles in its window. Each button for installing or removing a translation calls
// BibleInstaller (#418). tst_bibleinstaller tests what the buttons do. All the text is made up.
class BiblesPaneTest : public OperatorHarness
{
    Q_OBJECT

    BibleLibrary *m_bibles = nullptr;
    BibleInstaller *m_installer = nullptr;
    int m_files = 0;
    QUrl m_opened;   // the link that would open in the browser

    QUrl zipFile()
    {
        const QString path = m_dir.filePath(QStringLiteral("spatest%1_usfx.zip").arg(++m_files));
        const QByteArray notice = "<h1>Versión de Prueba</h1><p>Copyright &copy; 2020 Test Press</p>"
                                  "<p>This translation is made available to you under the terms of the Creative Commons "
                                  "Attribution license 4.0.</p>";
        return syntheticdeck::write(path, {{"spatest_usfx.xml", installableUsfx()}, {"copr.htm", notice}})
            ? QUrl::fromLocalFile(path) : QUrl();
    }

    QQuickWindow *biblesPage()
    {
        QQuickWindow *window = activeOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Bibles"));
        QQuickItem *pane = findItem(settings->contentItem(), "biblesPane");
        if (!QTest::qWaitFor([&] { return pane->isVisible() && settings->isExposed(); }))
            qFatal("the Bibles page didn't open");
        settings->resize(settings->width(), 900);
        QTest::qWait(0);
        return settings;
    }

    // Chooses `file` as the operator does in the system's dialog.
    static void chooseFile(QQuickWindow *settings, const QUrl &file)
    {
        click(settings, "installTranslation");
        auto *files = settings->findChild<QObject *>("installTranslationFile");
        QVERIFY(files);
        QTRY_VERIFY(files->property("visible").toBool());
        // This test uses Qt's own dialog instead of the system's. It only accepts a file picked in its list.
        QVERIFY(QMetaObject::invokeMethod(files, "close"));
        QTRY_VERIFY(!files->property("visible").toBool());
        files->setProperty("selectedFile", file);
        QCOMPARE(files->property("selectedFile").toUrl(), file);
        QVERIFY(QMetaObject::invokeMethod(files, "accepted"));
    }

    static QObject *dialog(QQuickWindow *settings, const char *name) { return settings->findChild<QObject *>(name); }
    static bool opened(QQuickWindow *settings, const char *name) { return dialog(settings, name)->property("opened").toBool(); }

    void installDirectly()
    {
        QVERIFY(m_installer->read(zipFile()));
        QTRY_COMPARE(m_installer->status(), Status::Ready);
        QVERIFY(m_installer->install("VPX", "Versión de Prueba", "open_license", "Versión de Prueba, © 2020 Test Press, CC BY 4.0"));
        QTRY_COMPARE(m_installer->status(), Status::Idle);
        QVERIFY2(!m_installer->failed(), qPrintable(m_installer->report()));
    }

    static void saveSnapshot(QQuickWindow *window, const QString &name)
    {
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        if (!dir.isEmpty()) {
            QTest::qWait(300);   // dialogs fade in
            window->grabWindow().save(dir + '/' + name + ".png");
        }
    }

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        m_installer = m_engine->singletonInstance<BibleInstaller *>("Visualis.Ui", "BibleInstaller");
        QVERIFY(m_bibles && m_installer);
        const QString bibles = writeTestBiblesFrom(m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_files)),
                                                   QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"),
                                                   {"KJV", "BSB"});
        QVERIFY(!bibles.isEmpty());
        m_bibles->setBiblesPath(bibles);
    }
    void cleanup() { m_engine.reset(); }

    // A bundled translation can't be removed (#573).
    void rightClickingATranslation()
    {
        installDirectly();
        QQuickWindow *settings = biblesPage();
        const auto open = [&](const QString &abbrev) {
            return rightClickOpens(settings, centreOf(*item(settings, "translationRow" + abbrev)), settings, "translationMenu",
                                   [&] { return QVariantList{m_bibles->property("defaultTranslation"), m_bibles->property("translations")}; });
        };
        const QString now = m_bibles->property("defaultTranslation").toString();
        const QString other = now == "KJV" ? "BSB" : "KJV";
        QCOMPARE(open(now), QString());
        QCOMPARE(menuTexts(openMenu(settings)), QStringList({"(Make Default)"}));
        QTest::keyClick(settings, Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(settings));
        QCOMPARE(open(other), QString());
        QVERIFY(chooseFromMenu(settings, openMenu(settings), "defaultTranslationItem"));
        QCOMPARE(m_bibles->property("defaultTranslation").toString(), other);

        QCOMPARE(open("VPX"), QString());
        QCOMPARE(menuTexts(openMenu(settings)), QStringList({"Make Default", "-", "Remove…"}));
        QVERIFY(chooseFromMenu(settings, openMenu(settings), "removeTranslationItem"));
        QTRY_VERIFY(opened(settings, "removeTranslationDialog"));
    }

    void aTranslationIsInstalledFromTheDialog()
    {
        QQuickWindow *settings = biblesPage();
        chooseFile(settings, zipFile());
        QTRY_VERIFY(opened(settings, "installTranslationDialog"));
        QTRY_COMPARE(m_installer->status(), Status::Ready);
        QQuickItem *accept = item(settings, "installAccept");
        QVERIFY(!accept->isEnabled());
        QVERIFY(item(settings, "installNotice")->property("text").toString().contains("© 2020 Test Press"));
        QVERIFY(!item(settings, "installNoNotice")->isVisible());
        QCOMPARE(item(settings, "installMissing")->property("text").toString(), "");
        saveSnapshot(settings, "install-dialog-empty");

        // Neither license is chosen at first, and Install is disabled until everything is filled in.
        QVERIFY(!item(settings, "installPublicDomain")->property("checked").toBool());
        QVERIFY(!item(settings, "installOpenLicense")->property("checked").toBool());
        item(settings, "installAbbreviation")->setProperty("text", "VPX");
        item(settings, "installName")->setProperty("text", "Versión de Prueba");
        QVERIFY(!accept->isEnabled());
        QCOMPARE(item(settings, "installMissing")->property("text").toString(), "Choose why the church may use it.");
        click(settings, "installOpenLicense");
        QVERIFY(!accept->isEnabled());
        item(settings, "installAttribution")->setProperty("text", "Versión de Prueba, © 2020 Test Press, CC BY 4.0");
        QVERIFY(accept->isEnabled());
        saveSnapshot(settings, "install-dialog-filled");

        click(settings, "installAccept");
        QTRY_VERIFY(!opened(settings, "installTranslationDialog"));
        QTRY_VERIFY(findItem(settings->contentItem(), "removeTranslationVPX"));
        QCOMPARE(item(settings, "installReport")->property("text").toString(), "VPX is installed.");

        // The dialog is empty again the next time it opens.
        chooseFile(settings, zipFile());
        QTRY_COMPARE(m_installer->status(), Status::Ready);
        QCOMPARE(item(settings, "installAbbreviation")->property("text").toString(), "");
        QVERIFY(!item(settings, "installOpenLicense")->property("checked").toBool());
    }

    void installingItAgainAsksFirst()
    {
        installDirectly();
        QQuickWindow *settings = biblesPage();
        chooseFile(settings, zipFile());
        QTRY_COMPARE(m_installer->status(), Status::Ready);
        item(settings, "installAbbreviation")->setProperty("text", "VPX");
        item(settings, "installName")->setProperty("text", "New name");
        click(settings, "installPublicDomain");
        QTRY_VERIFY(item(settings, "installAccept")->isEnabled());
        click(settings, "installAccept");
        QTRY_VERIFY(opened(settings, "replaceTranslationDialog"));
        QCOMPARE(m_installer->status(), Status::Ready);
        QVERIFY(QMetaObject::invokeMethod(dialog(settings, "replaceTranslationDialog"), "accept"));
        QTRY_COMPARE(m_installer->status(), Status::Idle);
        QVERIFY2(!m_installer->failed(), qPrintable(m_installer->report()));
        QTRY_VERIFY(!opened(settings, "installTranslationDialog"));
        QCOMPARE(readInstalledBibles(installedBiblesPath(m_songs->folder())).translations.first().name, "New name");
    }

    // Safari unpacks a zip, and the XML inside it has no notice.
    void aFileWithoutANoticeSaysWhereToLook()
    {
        QQuickWindow *settings = biblesPage();
        chooseFile(settings, writeInstallable(m_dir.filePath("spatest_usfx.xml")));
        QTRY_VERIFY(opened(settings, "installTranslationDialog"));
        QTRY_COMPARE(m_installer->status(), Status::Ready);
        QTRY_VERIFY(item(settings, "installNoNotice")->isVisible());
        QVERIFY(item(settings, "installNoNotice")->property("text").toString().contains("copr.htm"));
        click(settings, "installCancel");
        QTRY_VERIFY(!opened(settings, "installTranslationDialog"));
    }

    void aFileThatIsntABibleSaysWhyInTheDialog()
    {
        QQuickWindow *settings = biblesPage();
        chooseFile(settings, writeInstallable(m_dir.filePath("notes.xml"), "Just notes."));
        QTRY_VERIFY(opened(settings, "installTranslationDialog"));
        QTRY_VERIFY(item(settings, "installProblem")->isVisible());
        QVERIFY(item(settings, "installProblem")->property("text").toString().contains("isn't a USFX Bible"));
        QVERIFY(!findItem(settings->contentItem(), "installAccept") || !item(settings, "installAccept")->isVisible());
        click(settings, "installCancel");
        QTRY_VERIFY(!opened(settings, "installTranslationDialog"));
    }

    void cancelForgetsTheFile()
    {
        QQuickWindow *settings = biblesPage();
        chooseFile(settings, zipFile());
        QTRY_COMPARE(m_installer->status(), Status::Ready);
        QTRY_VERIFY(opened(settings, "installTranslationDialog"));
        click(settings, "installCancel");
        QCOMPARE(m_installer->status(), Status::Idle);
    }

    void removeAsksAndRemoves()
    {
        installDirectly();
        QVERIFY(m_bibles->setDefaultTranslation("VPX"));
        QQuickWindow *settings = biblesPage();
        QTRY_VERIFY(findItem(settings->contentItem(), "removeTranslationVPX"));
        click(settings, "removeTranslationVPX");
        QTRY_VERIFY(opened(settings, "removeTranslationDialog"));
        const QString text = item(settings, "removeTranslationText")->property("text").toString();
        QVERIFY2(text.contains("KJV becomes the default"), qPrintable(text));
        saveSnapshot(settings, "remove-translation");
        QVERIFY(QMetaObject::invokeMethod(dialog(settings, "removeTranslationDialog"), "accept"));
        QTRY_VERIFY(!findItem(settings->contentItem(), "removeTranslationVPX"));
        QCOMPARE(m_bibles->defaultTranslation(), "KJV");
    }

    void theLinkOpensTheBrowser()
    {
        QDesktopServices::setUrlHandler("https", this, "openedUrl");
        QQuickWindow *settings = biblesPage();
        QVERIFY(m_opened.isEmpty());
        QQuickItem *link = item(settings, "ebibleLink");
        QVERIFY(link->property("text").toString().contains("href=\"https://ebible.org/find/\""));
        QVERIFY(QMetaObject::invokeMethod(link, "linkActivated", Q_ARG(QString, "https://ebible.org/find/")));
        QDesktopServices::unsetUrlHandler("https");
        QCOMPARE(m_opened, QUrl("https://ebible.org/find/"));
    }

    void aMissingOneSaysWhatToDo()
    {
        installDirectly();
        const QString library = m_songs->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        QVERIFY(QFile::remove(installedBiblesPath(library)));
        QVERIFY(m_songs->openLibrary(library));
        QVERIFY(m_installer->read(zipFile()));
        QTRY_COMPARE(m_installer->status(), Status::Ready);
        QVERIFY(m_installer->install("SBT", "Sample Bible Text", "public_domain", ""));
        QTRY_COMPARE(m_installer->status(), Status::Idle);
        QQuickWindow *settings = biblesPage();
        QTRY_VERIFY(findItem(settings->contentItem(), "translationNoteVPX"));
        QCOMPARE(item(settings, "translationNoteVPX")->property("text").toString(),
                 "Not installed on this Mac. Install it again from its file.");
        QVERIFY(!item(settings, "translationNoteSBT")->isVisible());
        saveSnapshot(settings, "bibles-page");
    }

    // #208. tst_apibiblechooser and tst_apibibles test what the buttons do.
    void translationsAreChosenFromApiBible()
    {
        if (!CredentialStore::isSupported())
            QSKIP("no credential store on this system yet");
        requireTestKeychain();
        const auto store = BibleKeys::keychainStores()(BibleKeys::kApiBible);
        const auto cleanUp = qScopeGuard([store] { store->remove(); });
        QVERIFY(store->saveSecret("synthetic-key").ok);
        FakeApiBible server;
        server.on("/v1/bibles", {200, R"({"data":[
            {"id":"nxt-01","abbreviation":"NXT","name":"Next Test Bible","copyright":"Next Test Bible, Copyright 2020 Test Press. example.org"},
            {"id":"abc-01","abbreviation":"ABC","name":"A Better Copy","copyright":"Copyright 2019 Test Press. All rights reserved."},
            {"id":"cba-01","abbreviation":"CBA","name":"Copied Bible, Again","copyright":"Copyright 2018 Test Press. All rights reserved."},
            {"id":"kjv-01","abbreviation":"KJV","name":"King James Version","copyright":"PUBLIC DOMAIN"}]})"});
        m_engine->singletonInstance<ApiBibles *>("Visualis.Ui", "ApiBibles")->setBaseUrl(server.url());

        QQuickWindow *settings = biblesPage();
        QTRY_VERIFY(item(settings, "api-bibleChoose")->isEnabled());
        click(settings, "api-bibleChoose");
        QTRY_VERIFY(opened(settings, "chooseBiblesDialog"));
        QTRY_VERIFY(findItem(settings->contentItem(), "chooseBiblenxt-01"));
        QVERIFY(!item(settings, "chooseBiblekjv-01")->isEnabled());
        QVERIFY(!item(settings, "chooseBiblesSave")->isEnabled());
        for (const char *tick : {"chooseBiblenxt-01", "chooseBibleabc-01", "chooseBiblecba-01"})
            click(settings, tick);
        saveSnapshot(settings, "choose-translations");
        click(settings, "chooseBiblesSave");
        QTRY_VERIFY(!opened(settings, "chooseBiblesDialog"));

        QTRY_VERIFY(findItem(settings->contentItem(), "translationCopyrightNXT"));
        QVERIFY(item(settings, "translationCopyrightNXT")->isVisible());
        QVERIFY(!item(settings, "translationCopyrightKJV")->isVisible());
        const QString links = item(settings, "translationLinksNXT")->property("text").toString();
        QVERIFY2(links.contains("href=\"https://example.org\"") && links.contains("href=\"https://api.bible\""), qPrintable(links));
        QVERIFY(!item(settings, "defaultTranslationNote")->isVisible());
        QVERIFY(m_bibles->setDefaultTranslation("NXT"));
        QTRY_VERIFY(item(settings, "defaultTranslationNote")->isVisible());
        settings->resize(settings->width(), 1250);
        QTest::qWait(0);
        saveSnapshot(settings, "bibles-page-api");

        // The search field and the Cancel button.
        click(settings, "api-bibleChoose");
        QTRY_VERIFY(findItem(settings->contentItem(), "chooseBiblenxt-01"));
        item(settings, "chooseBiblesSearch")->setProperty("text", "better");
        QTRY_VERIFY(!findItem(settings->contentItem(), "chooseBiblenxt-01"));
        QVERIFY(findItem(settings->contentItem(), "chooseBibleabc-01"));
        click(settings, "chooseBiblesCancel");
        QTRY_VERIFY(!opened(settings, "chooseBiblesDialog"));

        // Without a key, they can still be removed.
        store->remove();
        m_engine->singletonInstance<BibleKeys *>("Visualis.Ui", "BibleKeys")->removeKey(BibleKeys::kApiBible);
        QTRY_VERIFY(item(settings, "api-bibleChoose")->isEnabled());
        click(settings, "api-bibleChoose");
        QTRY_VERIFY(item(settings, "chooseBiblesProblem")->isVisible());
        QTRY_VERIFY(findItem(settings->contentItem(), "chooseBiblenxt-01"));
        saveSnapshot(settings, "choose-translations-no-key");
        click(settings, "chooseBiblenxt-01");
        click(settings, "chooseBiblesSave");
        QTRY_VERIFY(!findItem(settings->contentItem(), "translationCopyrightNXT"));
    }

    void theOldNltKeyCanBeRemoved()
    {
        if (!CredentialStore::isSupported())
            QSKIP("no credential store on this system yet");
        requireTestKeychain();
        const auto store = BibleKeys::keychainStores()(QStringLiteral("nlt"));
        const auto cleanUp = qScopeGuard([store] { store->remove(); });
        QVERIFY(store->saveSecret("synthetic-key").ok);
        QQuickWindow *settings = biblesPage();
        settings->resize(settings->width(), 1250);
        QTRY_VERIFY(item(settings, "oldNltKey")->isVisible());
        QTRY_VERIFY(item(settings, "removeOldNltKey")->isEnabled());
        click(settings, "removeOldNltKey");
        QTRY_VERIFY(!item(settings, "oldNltKey")->isVisible());
        QVERIFY(!store->loadSecret());
    }

public slots:
    void openedUrl(const QUrl &url) { m_opened = url; }
};

QTEST_MAIN(BiblesPaneTest)
#include "tst_biblespane.moc"

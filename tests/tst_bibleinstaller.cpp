#include "installablebible.h"
#include "otherprogram.h"
#include "syntheticdeck.h"
#include "testbibles.h"

#include "library/globalsearch.h"
#include "library/library.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "scripture/bibleinstaller.h"
#include "scripture/biblelibrary.h"
#include "scripture/installedbibles.h"
#include "scripture/itempassage.h"
#include "scripture/passageeditor.h"
#include "scripture/passagelookup.h"
#include "scripture/translationstore.h"
#include "service/servicestore.h"

#include <QDir>
#include <QElapsedTimer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>

using namespace visualis;
using Status = BibleInstaller::Status;

namespace {

const QString kNotice = QStringLiteral("Versión de Prueba, © 2020 Test Press, CC BY 4.0");

QVariantMap rowOf(const BibleLibrary &bibles, const QString &abbrev)
{
    for (const QVariant &t : bibles.translations())
        if (t.toMap().value("abbrev").toString() == abbrev)
            return t.toMap();
    return {};
}

// Another program, such as a sync tool, that has the installed Bibles of `library` locked.
class LockedBibles
{
public:
    explicit LockedBibles(const QString &library)
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", kName);
        db.setDatabaseName(installedBiblesPath(library));
        m_held = db.open() && QSqlQuery(db).exec("BEGIN EXCLUSIVE");
    }
    ~LockedBibles()
    {
        QSqlDatabase::database(kName, false).close();
        QSqlDatabase::removeDatabase(kName);
    }
    bool held() const { return m_held; }

private:
    static constexpr char kName[] = "holds-the-bibles";
    bool m_held = false;
};

constexpr int kRetried = 700;   // ms, after which a text that couldn't be read has been tried again

const QString kCantBeRead = QStringLiteral("Acts 8:36 shows in BSB: The text of RVX can't be read right now.");

} // namespace

// Tests installing and removing a translation, and what shows it (#418). All the text is made up.
class BibleInstallerTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_files = 0;

    QString fresh(const QString &name) { return m_dir.filePath(QStringLiteral("%1-%2").arg(++m_files).arg(name)); }

    QString buildBibles()
    {
        return writeTestBiblesFrom(fresh("bibles.sqlite"), QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"),
                                   {"KJV", "BSB"});
    }

    struct App {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles;
        ServiceList services;
        PassageLookup lookup;
        BibleInstaller installer;
        Template look;

        explicit App(const QString &biblesPath)
            : bibles(&songs, biblesPath), services(&songs, &live), lookup(&services, &live, &bibles),
              installer(&songs, &bibles)
        {
            services.followBibles(&bibles);
        }
    };

    void install(App &app, const QString &abbrev = QStringLiteral("RVX"), const QByteArray &word = "Palabra")
    {
        QVERIFY(app.installer.read(writeInstallable(fresh("x_usfx.xml"), installableUsfx(word))));
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        QVERIFY(app.installer.install(abbrev, "Versión de Prueba", "open_license", kNotice));
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QVERIFY2(!app.installer.failed(), qPrintable(app.installer.report()));
    }

    static ServiceItem reading(const QString &reference, const QStringList &translations = {},
                               PassageLayout layout = PassageLayout::Single)
    {
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.title = item.body = reference;
        itempassage::setTranslations(item.passage, translations);
        itempassage::setLayout(item.passage, layout);
        return item;
    }

    static void openService(App &app, const QList<ServiceItem> &items, const QString &title = QStringLiteral("Sunday"))
    {
        Service service;
        service.title = title;
        service.date = QDate(2026, 12, 27);
        service.items = items;
        QVERIFY(ServiceStore(*app.songs.library()).save(service).ok);
        QVERIFY(app.services.openService(service.id.toString(QUuid::WithoutBraces)));
    }

    static Content firstSlide(const App &app, int item = 0)
    {
        return app.services.slidesFor(item).value(0).toMap().value("content").value<Content>();
    }
    static QString warnings(const App &app)
    {
        return app.services.items().value(0).toMap().value("warnings").toString();
    }

    // `item` with the church's own scripture template, which App::look then holds.
    static ServiceItem withLook(App &app, ServiceItem item)
    {
        app.look = builtInScriptureTemplate();
        app.look.id = QUuid();
        app.look.name = QStringLiteral("Ours");
        saveLook(app);
        item.overrides.insert("template", app.look.id.toString(QUuid::WithoutBraces));
        return item;
    }
    static void saveLook(App &app)
    {
        app.look.region("main")->style.maxSize *= 0.9;
        const TemplateStore::Result saved = app.songs.templateLibrary()->save(app.look);
        QVERIFY2(saved.ok, qPrintable(saved.error));
    }

private slots:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void aFileIsReadAndInstalled()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        const QString path = fresh("x_usfx.zip");
        QVERIFY(syntheticdeck::write(path, {{"x_usfx.xml", installableUsfx()}, {"copr.htm", "<p>&copy; Test Press</p>"}}));

        QVERIFY(app.installer.read(QUrl::fromLocalFile(path)));
        QCOMPARE(app.installer.status(), Status::Reading);
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        QCOMPARE(app.installer.fileName(), QFileInfo(path).fileName());
        QCOMPARE(app.installer.found(), "2 of the Bible's 66 books, 3 verses");
        QCOMPARE(app.installer.notice(), "© Test Press");

        QVERIFY(app.installer.install(" RVX ", "Versión de Prueba", "open_license", kNotice));
        QCOMPARE(app.installer.status(), Status::Installing);
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QVERIFY(!app.installer.failed());
        QCOMPARE(app.installer.report(), "RVX is installed.");
        const QVariantMap row = rowOf(app.bibles, "RVX");
        QCOMPARE(row.value("source").toString(), "Installed");
        QCOMPARE(row.value("status").toString(), "Ready");
        QCOMPARE(row.value("installed").toBool(), true);
        QCOMPARE(row.value("ready").toBool(), true);
        QCOMPARE(row.value("bundled").toBool(), false);
        QCOMPARE(row.value("note").toString(), "");
    }

    void aFileThatCantBeInstalledSaysWhy()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        QVERIFY(app.installer.read(writeInstallable(fresh("notes.xml"), "Just notes.")));
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QVERIFY(app.installer.failed());
        QVERIFY2(app.installer.report().contains("isn't a USFX Bible"), qPrintable(app.installer.report()));
        QVERIFY(!app.installer.install("RVX", "Name", "public_domain", ""));
        // The dialog showed the report, so closing the dialog clears it.
        app.installer.cancel();
        QCOMPARE(app.installer.report(), "");
        QVERIFY(!app.installer.failed());
    }

    void nothingIsInstalledWithoutALicenseBasis()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        QVERIFY(app.installer.read(writeInstallable(fresh("x_usfx.xml"))));
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        QVERIFY(!app.installer.problem("RVX", "Name", "", "").isEmpty());
        QVERIFY(!app.installer.problem("RVX", "Name", "open_license", "").isEmpty());
        QVERIFY(!app.installer.problem("KJV", "Name", "public_domain", "").isEmpty());
        QCOMPARE(app.installer.problem("RVX", "Name", "public_domain", ""), "");
        QVERIFY(!app.installer.install("RVX", "Name", "", ""));
        QCOMPARE(app.installer.status(), Status::Ready);
        QVERIFY(rowOf(app.bibles, "RVX").isEmpty());
    }

    void cancellingLeavesNothing_data()
    {
        QTest::addColumn<bool>("whileInstalling");
        QTest::newRow("while reading") << false;
        QTest::newRow("while installing") << true;
    }

    void cancellingLeavesNothing()
    {
        QFETCH(bool, whileInstalling);
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        const QUrl file = writeInstallable(fresh("x_usfx.xml"));
        QSemaphore started, go;
        const auto hold = [&](const std::atomic_bool &) { started.release(); go.acquire(); };
        if (!whileInstalling)
            app.installer.setBeforeJob(hold);
        QVERIFY(app.installer.read(file));
        if (whileInstalling) {
            QTRY_COMPARE(app.installer.status(), Status::Ready);
            app.installer.setBeforeJob(hold);
            QVERIFY(app.installer.install("RVX", "Name", "public_domain", ""));
        }
        QVERIFY(started.tryAcquire(1, 10000));
        app.installer.cancel();
        QCOMPARE(app.installer.status(), Status::Idle);
        // The next file waits for the stopped job, and is then read.
        QVERIFY(app.installer.read(file));
        QCOMPARE(app.installer.status(), Status::Reading);
        app.installer.setBeforeJob({});
        go.release();
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        QVERIFY(rowOf(app.bibles, "RVX").isEmpty());
        QVERIFY(!QFileInfo::exists(installedBiblesPath(app.songs.folder())));
    }

    // #637: a library that was locked when it opened lists no translations yet. There is no known reason to refuse the
    // picked one, and the reading expands in the fallback. It is refused, because the operator asked for RVX.
    void aPickedTranslationIsNeverShownInTheFallback()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(app.lookup.show("Ps 1:1"));
        const LiveItem shown = app.live.item();
        QVERIFY(useRollbackJournal(*app.songs.library()));
        {
            OtherProgram other(app.songs.folder());
            QVERIFY(other.holdExclusiveLock());
            app.bibles.setBiblesPath(app.bibles.biblesPath());
        }
        QVERIFY(app.bibles.translations().isEmpty());
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);
        QVERIFY(!app.lookup.show("Acts 8:36", "RVX"));
        QCOMPARE(app.live.item(), shown);
        QCOMPARE(reported.size(), 1);
        QCOMPARE(reported.first().first().toString(),
                 QStringLiteral("Nothing was shown: RVX can't show Acts 8:36 right now. Try again in a moment."));

        QTRY_COMPARE(app.bibles.translations().size(), 3);
        QVERIFY(app.lookup.show("Acts 8:36", "RVX"));
        QVERIFY(app.live.content().regions.value("main").text.contains("Palabra tres."));
    }

    void aLockedLibraryLetsTheOperatorTryAgain()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        QVERIFY(app.installer.read(writeInstallable(fresh("x_usfx.xml"))));
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        {
            OtherProgram other(app.songs.folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(app.installer.install("RVX", "Name", "public_domain", ""));
            QTRY_COMPARE(app.installer.status(), Status::Ready);
            QVERIFY(app.installer.failed());
            QVERIFY2(app.installer.report().contains("in use"), qPrintable(app.installer.report()));
        }
        QVERIFY(app.installer.install("RVX", "Name", "public_domain", ""));
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QVERIFY(!app.installer.failed());
        QCOMPARE(rowOf(app.bibles, "RVX").value("ready").toBool(), true);
    }

    void openingAnotherLibraryStopsTheInstall()
    {
        App app(buildBibles());
        const QString first = fresh("library"), second = fresh("library");
        QVERIFY(app.songs.openLibrary(first));
        QVERIFY(app.installer.read(writeInstallable(fresh("x_usfx.xml"))));
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        QSemaphore started, go;
        app.installer.setBeforeJob([&](const std::atomic_bool &) { started.release(); go.acquire(); });
        QVERIFY(app.installer.install("RVX", "Name", "public_domain", ""));
        QVERIFY(started.tryAcquire(1, 10000));
        QVERIFY(app.songs.openLibrary(second));
        QCOMPARE(app.installer.status(), Status::Idle);
        QVERIFY(app.installer.failed());

        // The next job starts only after the stopped one has ended and its result was dropped.
        app.installer.setBeforeJob({});
        QVERIFY(app.installer.read(writeInstallable(fresh("x_usfx.xml"))));
        go.release();
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        for (const QString &library : {second, first}) {
            QVERIFY(app.songs.openLibrary(library));
            QVERIFY(rowOf(app.bibles, "RVX").isEmpty());
            QVERIFY(!QFileInfo::exists(installedBiblesPath(library)));
        }
    }

    void aRemovalWaitsForACancelledJob()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QSemaphore started, go;
        app.installer.setBeforeJob([&](const std::atomic_bool &) { started.release(); go.acquire(); });
        QVERIFY(app.installer.read(writeInstallable(fresh("x_usfx.xml"))));
        QVERIFY(started.tryAcquire(1, 10000));
        app.installer.cancel();
        app.installer.setBeforeJob({});
        QVERIFY(app.installer.remove("RVX"));
        QCOMPARE(app.installer.status(), Status::Removing);
        go.release();
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QCOMPARE(app.installer.report(), "RVX was removed.");
        QVERIFY(rowOf(app.bibles, "RVX").isEmpty());
    }

    // Both use the same names for their files.
    void aRemovalRightAfterACancelledInstallStillWorks()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(app.installer.read(writeInstallable(fresh("x_usfx.xml"))));
        QTRY_COMPARE(app.installer.status(), Status::Ready);
        QVERIFY(app.installer.install("TWO", "Name", "public_domain", ""));
        // Its files are ready, but this thread hasn't been notified yet.
        const QString path = installedBiblesPath(app.songs.folder());
        for (int i = 0; i < 1000 && !QFileInfo::exists(path + ".previous"); ++i)
            QThread::msleep(10);
        QVERIFY(QFileInfo::exists(path + ".previous"));
        app.installer.cancel();
        QVERIFY(app.installer.remove("RVX"));
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QVERIFY2(!app.installer.failed(), qPrintable(app.installer.report()));
        QVERIFY(readInstalledBibles(path).translations.isEmpty());
        QVERIFY(rowOf(app.bibles, "RVX").isEmpty() && rowOf(app.bibles, "TWO").isEmpty());
        QCOMPARE(QDir(app.songs.folder()).entryList({"installed-bibles*"}), QStringList{"installed-bibles.sqlite"});
    }

    void aReadingShowsAnInstalledTranslationWithItsAttribution()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        openService(app, {reading("Acts 8:36", {"RVX"})});
        QCOMPARE(warnings(app), "");
        QVERIFY(firstSlide(app).regions.value("main").text.contains("Palabra tres."));
        QCOMPARE(firstSlide(app).regions.value("attribution").text, kNotice);
    }

    void itShowsSideBySideWithABundledOne()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        openService(app, {reading("Acts 8:36", {"KJV", "RVX"}, PassageLayout::SideBySide)});
        QCOMPARE(warnings(app), "");
        QVERIFY(firstSlide(app).regions.value("main").text.contains("A verse."));
        QVERIFY(firstSlide(app).regions.value("main_2").text.contains("Palabra tres."));
    }

    void aBookItLacksFallsBack()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        openService(app, {reading("Psalm 1:1", {"RVX"})});
        QCOMPARE(warnings(app), "Psalm 1:1 shows in BSB: RVX doesn't have Psalms.");
    }

    void lookupAndSearchUseIt()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(app.bibles.setDefaultTranslation("RVX"));
        QVERIFY(app.lookup.show("John 3:16"));
        QVERIFY(app.live.content().regions.value("main").text.contains("Palabra uno."));

        GlobalSearch search(&app.songs, nullptr, &app.bibles);
        search.setQuery("palabra dos");
        QTRY_COMPARE(search.verses().size(), 1);
        QCOMPARE(search.verses().first().toMap().value("reference").toString(), "John 3:17");
        // After a text is replaced, the same words are searched for again.
        install(app, "RVX", "Otra");
        QTRY_COMPARE(search.verses().size(), 0);
    }

    void theReadingTabListsIt()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        openService(app, {reading("Acts 8:36", {"RVX"})});
        PassageEditor editor(&app.songs, &app.services, &app.bibles);
        editor.setItemId(app.services.items().value(0).toMap().value("id").toString());
        QVariantMap listed;
        for (const QVariant &t : editor.translations())
            if (t.toMap().value("abbrev") == "RVX")
                listed = t.toMap();
        QCOMPARE(listed.value("status").toString(), "Installed");
        QCOMPARE(listed.value("pastable").toBool(), false);
    }

    // Installing, replacing and removing don't change the live reading. Everything that isn't live updates.
    void aLiveReadingStaysOnScreen()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        openService(app, {reading("Acts 8:36", {"RVX"}), reading("Acts 8:36", {"RVX"})});
        QVERIFY(app.services.goLive(0));
        const Content fallback = app.live.content();
        QCOMPARE(fallback.regions.value("attribution").text, "BSB");
        install(app);
        QCOMPARE(app.live.content(), fallback);
        QVERIFY(firstSlide(app, 1).regions.value("main").text.contains("Palabra tres."));

        QVERIFY(app.services.goLive(1));
        const LiveItem shown = app.live.item();
        install(app, "RVX", "Otra");
        QCOMPARE(app.live.item(), shown);
        QVERIFY(firstSlide(app, 0).regions.value("main").text.contains("Otra tres."));

        QVERIFY(app.installer.remove("RVX"));
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QCOMPARE(app.live.item(), shown);
        QCOMPARE(firstSlide(app, 0).regions.value("attribution").text, "BSB");
    }

    void installingItAgainNamesWhatItReplaces()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        QCOMPARE(app.installer.replaces("RVX"), "");
        install(app);
        QCOMPARE(app.installer.replaces(" rvx"), "Versión de Prueba");
        QCOMPARE(app.installer.replaces("KJV"), "");
        install(app, "RÉV");
        QCOMPARE(app.installer.replaces(QStringLiteral("rév").normalized(QString::NormalizationForm_D)), "Versión de Prueba");
    }

    void aRemovedDefaultIsKjvAgain()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(app.bibles.setDefaultTranslation("RVX"));
        QVERIFY(app.installer.remove("RVX"));
        QCOMPARE(app.installer.status(), Status::Removing);
        QTRY_COMPARE(app.installer.status(), Status::Idle);
        QCOMPARE(app.installer.report(), "RVX was removed.");
        QCOMPARE(app.bibles.defaultTranslation(), "KJV");
        QVERIFY(rowOf(app.bibles, "RVX").isEmpty());
        install(app);
        QCOMPARE(app.bibles.defaultTranslation(), "KJV");
    }

    void theServicesThatUseItAreNamed()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        openService(app, {reading("Acts 8:36", {"KJV", "rvx"}, PassageLayout::SideBySide)}, "Christmas");
        openService(app, {reading("Acts 8:36", {"KJV"})}, "Sunday");
        QCOMPARE(app.installer.usedBy("RVX").toStringList(), QStringList{"Christmas"});
        QCOMPARE(app.installer.usedBy("BSB").toStringList(), QStringList{});
    }

    void itCantBeTheFallback()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(!app.bibles.setFallbackTranslation("RVX"));
        QCOMPARE(app.bibles.fallbackTranslation(), "BSB");
    }

    // The operator does nothing, and the reading comes right once the text can be read.
    void aReadingComesRightAfterItsTextWasLocked()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        {
            const LockedBibles lock(app.songs.folder());
            QVERIFY(lock.held());
            openService(app, {reading("Acts 8:36", {"RVX"})});
            QCOMPARE(warnings(app), kCantBeRead);
            QCOMPARE(firstSlide(app).regions.value("attribution").text, "BSB");
            QTest::qWait(kRetried);
            QCOMPARE(warnings(app), kCantBeRead);
        }
        QTRY_COMPARE(warnings(app), "");
        QVERIFY(firstSlide(app).regions.value("main").text.contains("Palabra tres."));
        QCOMPARE(rowOf(app.bibles, "RVX").value("ready").toBool(), true);
    }

    void aLiveReadingStaysWhenItsTextCanBeReadAgain()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        {
            const LockedBibles lock(app.songs.folder());
            QVERIFY(lock.held());
            openService(app, {reading("Acts 8:36", {"RVX"}), reading("Acts 8:36", {"RVX"})});
            QVERIFY(app.services.goLive(0));
        }
        const LiveItem shown = app.live.item();
        QCOMPARE(app.live.content().regions.value("attribution").text, "BSB");
        QTRY_VERIFY(firstSlide(app, 1).regions.value("main").text.contains("Palabra tres."));
        QCOMPARE(app.live.item(), shown);
        QCOMPARE(warnings(app), kCantBeRead);   // of what's on screen

        QVERIFY(app.services.goLive(1));
        QVERIFY(app.live.content().regions.value("main").text.contains("Palabra tres."));
        QVERIFY(firstSlide(app, 0).regions.value("main").text.contains("Palabra tres."));
    }

    // Once a reading was rendered in RVX, a lock never puts it in BSB, whatever has the text read during it.
    void aLockLeavesRenderedReadingsAlone_data()
    {
        QTest::addColumn<std::function<void(App &, GlobalSearch &)>>("during");
        using During = std::function<void(App &, GlobalSearch &)>;
        QTest::newRow("a search") << During([](App &, GlobalSearch &search) { search.setQuery("palabra dos"); });
        QTest::newRow("a reading added") << During([](App &app, GlobalSearch &) {
            QVERIFY(app.services.addScripture(app.services.openId(), "John 3:16"));
        });
        QTest::newRow("a template saved") << During([](App &app, GlobalSearch &) { saveLook(app); });
        QTest::newRow("another output shape") << During([](App &app, GlobalSearch &) { app.services.setAudienceAspect(4.0 / 3); });
        QTest::newRow("another translation changed") << During([](App &app, GlobalSearch &) { app.bibles.installedChanged("ABC"); });
    }

    void aLockLeavesRenderedReadingsAlone()
    {
        QFETCH(std::function<void(App &, GlobalSearch &)>, during);
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(app.bibles.setDefaultTranslation("RVX"));
        GlobalSearch search(&app.songs, nullptr, &app.bibles);
        openService(app, {withLook(app, reading("Acts 8:36")),
                          reading("Acts 8:36", {"KJV", "RVX"}, PassageLayout::SideBySide)});
        QVERIFY(app.services.goLive(0));
        const auto allInRvx = [&app] {
            return app.live.content().regions.value("main").text.contains("Palabra tres.")
                && firstSlide(app, 0).regions.value("main").text.contains("Palabra tres.")
                && firstSlide(app, int(app.services.items().size()) - 1).regions.value("main_2").text.contains("Palabra tres.")
                && warnings(app).isEmpty();
        };
        QVERIFY(allInRvx());
        {
            const LockedBibles lock(app.songs.folder());
            QVERIFY(lock.held());
            during(app, search);
            QVERIFY(allInRvx());
            QTest::qWait(kRetried);
            QVERIFY(allInRvx());
            QCOMPARE(rowOf(app.bibles, "RVX").value("ready").toBool(), true);
        }
        QSignalSpy readAgain(&app.bibles, &BibleLibrary::changed);
        QTRY_VERIFY(!readAgain.isEmpty());
        QVERIFY(allInRvx());
    }

    // The text can be read again, but BibleLibrary hasn't tried yet.
    // The reading isn't open when its translation is replaced, so nothing looks its verses up again.
    void aLockAfterAReplacementNeverBringsTheOldTextBack()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        openService(app, {reading("Acts 8:36", {"RVX"})}, "Next week");
        const QString nextWeek = app.services.openId();
        QVERIFY(firstSlide(app).regions.value("main").text.contains("Palabra tres."));
        openService(app, {reading("John 3:16", {"KJV"})});
        install(app, "RVX", "Otra");
        {
            const LockedBibles lock(app.songs.folder());
            QVERIFY(lock.held());
            QVERIFY(app.services.openService(nextWeek));
            QCOMPARE(warnings(app), kCantBeRead);
        }
        QTRY_VERIFY(firstSlide(app).regions.value("main").text.contains("Otra tres."));
    }

    void aReadingLiveInTheFallbackStaysInItWhenItsTemplateIsSaved()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        {
            const LockedBibles lock(app.songs.folder());
            QVERIFY(lock.held());
            openService(app, {withLook(app, reading("Acts 8:36", {"RVX"}))});
            QVERIFY(app.services.goLive(0));
        }
        const QString shown = app.live.content().regions.value("main").text;
        saveLook(app);
        QCOMPARE(app.live.content().regions.value("main").text, shown);
        QCOMPARE(app.live.content().regions.value("attribution").text, "BSB");
        QCOMPARE(warnings(app), kCantBeRead);
        QTest::qWait(kRetried);
        QCOMPARE(app.live.content().regions.value("main").text, shown);
    }

    void aLibraryOpenedWhileItsTextIsLockedComesRight()
    {
        App app(buildBibles());
        const QString library = fresh("library");
        QVERIFY(app.songs.openLibrary(library));
        install(app);
        openService(app, {reading("Acts 8:36", {"RVX"})});
        QVERIFY(app.songs.openLibrary(fresh("library")));
        {
            const LockedBibles lock(library);
            QVERIFY(lock.held());
            QVERIFY(app.songs.openLibrary(library));
            QCOMPARE(rowOf(app.bibles, "RVX").value("status").toString(), "Can't be read");
            QCOMPARE(warnings(app), kCantBeRead);
        }
        QTRY_COMPARE(rowOf(app.bibles, "RVX").value("ready").toBool(), true);
        QCOMPARE(warnings(app), "");
    }

    void aSearchFindsTheVersesOnceTheTextCanBeRead()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(app.bibles.setDefaultTranslation("RVX"));
        GlobalSearch search(&app.songs, nullptr, &app.bibles);
        {
            const LockedBibles lock(app.songs.folder());
            QVERIFY(lock.held());
            QSignalSpy unread(&app.bibles, &BibleLibrary::changed);
            search.setQuery("palabra dos");
            QTest::qWait(kRetried);
            QCOMPARE(unread.size(), 0);   // nothing is rendered again while the text is still locked
            QCOMPARE(search.verses().size(), 0);
        }
        QTRY_COMPARE(search.verses().size(), 1);
    }

    // A sync tool may hold both files. The window mustn't wait for the library's lock to look at the text again.
    void readingTheTextAgainDoesntWaitForTheLibrary()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(useRollbackJournal(*app.songs.library()));
        {
            const LockedBibles lock(app.songs.folder());
            QVERIFY(lock.held());
            openService(app, {reading("Acts 8:36", {"RVX"})});
        }
        {
            OtherProgram other(app.songs.folder());
            QVERIFY(other.holdExclusiveLock());
            QElapsedTimer timer;
            timer.start();
            QTest::qWait(1000);
            QVERIFY2(timer.elapsed() < Library::kBusyTimeoutMs / 2, qPrintable(QString::number(timer.elapsed())));
            QCOMPARE(warnings(app), kCantBeRead);
        }
        QTRY_COMPARE(warnings(app), "");
    }

    // A backup restored on another Mac has the row and not the text.
    void oneWithoutItsTextSaysSoAndFallsBack()
    {
        App app(buildBibles());
        const QString library = fresh("library");
        QVERIFY(app.songs.openLibrary(library));
        install(app);
        QVERIFY(app.bibles.setDefaultTranslation("RVX"));
        QVERIFY(QFile::remove(installedBiblesPath(library)));
        QVERIFY(app.songs.openLibrary(fresh("library")));
        QVERIFY(app.songs.openLibrary(library));

        const QVariantMap row = rowOf(app.bibles, "RVX");
        QCOMPARE(row.value("ready").toBool(), false);
        QCOMPARE(row.value("note").toString(), "Not installed on this Mac. Install it again from its file.");
        QVERIFY2(app.bibles.status().contains("RVX"), qPrintable(app.bibles.status()));
        QCOMPARE(rowOf(app.bibles, "KJV").value("ready").toBool(), true);
        openService(app, {reading("Acts 8:36")});
        // The pre-service check lists the same warning.
        QCOMPARE(app.services.serviceCheck()->readings.first().warnings,
                 QStringList{"Acts 8:36 shows in BSB: RVX isn't installed on this Mac."});

        install(app);
        QCOMPARE(rowOf(app.bibles, "RVX").value("ready").toBool(), true);
        QCOMPARE(warnings(app), "");
    }

    // The window mustn't wait for another program's lock (#611). The translations are listed once the lock is released.
    void aLockedLibraryDoesntHoldUpReadingThemAgain()
    {
        App app(buildBibles());
        QVERIFY(app.songs.openLibrary(fresh("library")));
        install(app);
        QVERIFY(useRollbackJournal(*app.songs.library()));
        {
            OtherProgram other(app.songs.folder());
            QVERIFY(other.holdExclusiveLock());
            QElapsedTimer timer;
            timer.start();
            app.bibles.setBiblesPath(app.bibles.biblesPath());   // as opening the library does
            QVERIFY2(timer.elapsed() < Library::kBusyTimeoutMs / 2, qPrintable(QString::number(timer.elapsed())));
        }
        QTRY_COMPARE(rowOf(app.bibles, "RVX").value("ready").toBool(), true);
    }

    void aDamagedOrNewerFileLeavesTheBundledOnesWorking_data()
    {
        QTest::addColumn<bool>("newer");
        QTest::addColumn<QString>("status");
        QTest::addColumn<QString>("note");
        QTest::addColumn<QString>("warning");
        QTest::newRow("damaged") << false << "Damaged" << "Its text is damaged. Install it again from its file."
                                 << "Acts 8:36 shows in BSB: The text of RVX is damaged.";
        QTest::newRow("newer") << true << "Needs an update"
                               << "A newer Visualis installed it. Update Visualis on this Mac to use it."
                               << "Acts 8:36 shows in BSB: A newer Visualis installed RVX.";
    }

    void aDamagedOrNewerFileLeavesTheBundledOnesWorking()
    {
        QFETCH(bool, newer);
        QFETCH(QString, status);
        QFETCH(QString, note);
        QFETCH(QString, warning);
        App app(buildBibles());
        const QString library = fresh("library");
        QVERIFY(app.songs.openLibrary(library));
        install(app);
        QVERIFY(app.songs.openLibrary(fresh("library")));
        const QString path = installedBiblesPath(library);
        if (newer) {
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "newer");
                db.setDatabaseName(path);
                QVERIFY(db.open());
                QVERIFY(QSqlQuery(db).exec("PRAGMA user_version = 99"));
                db.close();
            }
            QSqlDatabase::removeDatabase("newer");
        } else {
            QVERIFY(!writeInstallable(path, QByteArray(5000, 'x')).isEmpty());
        }
        QVERIFY(app.songs.openLibrary(library));
        QCOMPARE(rowOf(app.bibles, "RVX").value("status").toString(), status);
        QCOMPARE(rowOf(app.bibles, "RVX").value("note").toString(), note);
        QCOMPARE(rowOf(app.bibles, "KJV").value("ready").toBool(), true);
        openService(app, {reading("Acts 8:36", {"KJV"})});
        QCOMPARE(warnings(app), "");
        openService(app, {reading("Acts 8:36", {"RVX"})});
        QCOMPARE(warnings(app), warning);
    }
};

QTEST_MAIN(BibleInstallerTest)
#include "tst_bibleinstaller.moc"

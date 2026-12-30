#include "library/library.h"
#include "library/librarybackup.h"
#include "library/librarylocation.h"
#include "library/libraryrestore.h"
#include "library/songeditor.h"
#include "library/songlibrary.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>
#include <QtTest>

#include <memory>

#include "otherprogram.h"
#include "testbuild.h"

// Tests which folder the library opens from (#353) at launch, and when the operator chooses
// one in the first-run setup or in Settings.
class LibraryLocationTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QVERIFY(m_dir.isValid());
        QSettings().clear();
        m_base = m_dir.filePath(QString::number(++m_n));
        QVERIFY(QDir().mkpath(m_base));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs);
        m_location = std::make_unique<LibraryLocation>(m_songs);
    }

    void cleanup()
    {
        m_location.reset();
        m_engine.reset();
    }

    void aFirstLaunchOpensNothingAndAsks()
    {
        launch();
        QCOMPARE(m_location->step(), LibraryLocation::Step::ChooseLibrary);
        QCOMPARE(m_location->offeredFolder(), path("Visualis"));   // not in Documents, which iCloud can sync (#630)
        QVERIFY(!m_location->offeredHoldsLibrary());
        QCOMPARE(m_location->missingFolder(), QString());
        QVERIFY(!m_songs->library());
        QCOMPARE(m_songs->error(), QString());   // no "couldn't be opened" banner behind the setup
        QVERIFY(!QFileInfo::exists(path("Visualis")));
        QVERIFY(!QFileInfo::exists(path("Documents/Visualis")));
    }

    void theRememberedFolderOpens()
    {
        const QString chosen = path("Church Library");
        QVERIFY(visualis::Library::open(chosen).library);
        QSettings().setValue("library/folder", chosen);

        launch();
        QCOMPARE(m_location->step(), LibraryLocation::Step::None);
        QVERIFY(m_songs->library());
        QCOMPARE(m_songs->folder(), chosen);
    }

    // A computer that ran Visualis before #353 has its library in Documents and remembers no folder.
    void aLibraryNobodyRememberedOpensAndIsRemembered_data()
    {
        QTest::addColumn<QStringList>("libraries");
        QTest::addColumn<QString>("opened");
        QTest::newRow("in Documents") << QStringList{"Documents/Visualis"} << "Documents/Visualis";
        QTest::newRow("in the home folder") << QStringList{"Visualis"} << "Visualis";
        QTest::newRow("in both") << QStringList{"Documents/Visualis", "Visualis"} << "Visualis";
    }
    void aLibraryNobodyRememberedOpensAndIsRemembered()
    {
        QFETCH(QStringList, libraries);
        QFETCH(QString, opened);
        for (const QString &folder : std::as_const(libraries))
            QVERIFY(visualis::Library::open(path(folder)).library);

        launch();
        QCOMPARE(m_location->step(), LibraryLocation::Step::None);
        QCOMPARE(m_songs->folder(), path(opened));
        QCOMPARE(QSettings().value("library/folder").toString(), path(opened));
        for (const QString &folder : {path("Visualis"), path("Documents/Visualis")})
            QCOMPARE(QFileInfo::exists(folder), libraries.contains(QDir(m_base).relativeFilePath(folder)));
    }

    // The library in Documents may be an old one, so it doesn't open in place of the one that failed.
    void aLibraryNobodyRememberedThatCantBeOpenedIsntRemembered()
    {
        QVERIFY(visualis::Library::open(path("Documents/Visualis")).library);
        QVERIFY(makeDamagedLibrary(path("Visualis")));

        launch();
        QVERIFY(!m_songs->library());
        QVERIFY(!m_songs->error().isEmpty());
        QCOMPARE(QSettings().value("library/folder").toString(), QString());
    }

    void aRememberedFolderThatsGoneIsAskedForNotCreated()
    {
        const QString gone = path("Unplugged Drive/Visualis");
        QSettings().setValue("library/folder", gone);

        launch();
        QCOMPARE(m_location->step(), LibraryLocation::Step::LibraryMissing);
        QCOMPARE(m_location->missingFolder(), gone);
        QVERIFY(!m_songs->library());
        QVERIFY(!QFileInfo::exists(gone));
        // It's still the folder this computer uses until another is chosen.
        QCOMPARE(QSettings().value("library/folder").toString(), gone);
    }

    // The setup never offers to start an empty library while one of the default folders holds a library.
    void aMissingLibraryGetsAnOffer_data()
    {
        QTest::addColumn<QString>("missing");
        QTest::addColumn<QString>("library");
        QTest::addColumn<QString>("offered");
        QTest::newRow("gone from Documents") << "Documents/Visualis" << "" << "Visualis";
        QTest::newRow("moved from Documents to the home folder") << "Documents/Visualis" << "Visualis" << "Visualis";
        QTest::newRow("gone from the home folder") << "Visualis" << "" << "Visualis";
        QTest::newRow("moved from the home folder to Documents") << "Visualis" << "Documents/Visualis" << "Documents/Visualis";
        QTest::newRow("gone from a drive, with an old one in Documents") << "Drive/Visualis" << "Documents/Visualis" << "Documents/Visualis";
    }
    void aMissingLibraryGetsAnOffer()
    {
        QFETCH(QString, missing);
        QFETCH(QString, library);
        QFETCH(QString, offered);
        QSettings().setValue("library/folder", path(missing));
        if (!library.isEmpty())
            QVERIFY(visualis::Library::open(path(library)).library);

        launch();
        QCOMPARE(m_location->step(), LibraryLocation::Step::LibraryMissing);
        QCOMPARE(m_location->missingFolder(), path(missing));
        QCOMPARE(m_location->offeredFolder(), path(offered));
        QCOMPARE(m_location->offeredHoldsLibrary(), !library.isEmpty());
        QVERIFY(!m_songs->library());
        QVERIFY(!QFileInfo::exists(path(missing)));
        QCOMPARE(QSettings().value("library/folder").toString(), path(missing));
    }

    void aChosenFolderOpensAndIsRemembered()
    {
        launch();
        const QString chosen = path("Church Library");

        QVERIFY(m_location->use(chosen));
        QCOMPARE(m_songs->folder(), chosen);
        QCOMPARE(QSettings().value("library/folder").toString(), chosen);
        QCOMPARE(m_location->report(), QString());
    }

    void aFolderThatCantBeOpenedLeavesTheOpenLibraryOpen()
    {
        const QString first = path("First");
        QVERIFY(m_location->use(first));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nSome lyrics\n"));
        const QString file = path("not a folder");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();

        QVERIFY(!m_location->use(file));
        QCOMPARE(m_songs->folder(), first);
        QCOMPARE(m_songs->error(), QString());
        QCOMPARE(m_songs->songs().size(), 1);
        QCOMPARE(QSettings().value("library/folder").toString(), first);
        QVERIFY2(m_location->report().contains(file), qPrintable(m_location->report()));
    }

    void noChangeWhileAServiceIsLive()
    {
        const QString first = path("First");
        QVERIFY(m_location->use(first));
        m_location->setLiveCheck([] { return true; });

        QVERIFY(!m_location->use(path("Second")));
        QCOMPARE(m_songs->folder(), first);
        QVERIFY(!QFileInfo::exists(path("Second")));
        QCOMPARE(QSettings().value("library/folder").toString(), first);
        QVERIFY2(m_location->report().contains("live"), qPrintable(m_location->report()));
    }

    // After a crash, recovery puts the last slide back on the outputs. When the library's folder
    // is missing at that launch, there's no library whose service could be lost, so the operator
    // can still choose its folder.
    void aMissingLibraryCanBeChosenWhileTheRecoveredSlideShows()
    {
        const QString moved = path("Moved");
        QVERIFY(visualis::Library::open(moved).library);
        QSettings().setValue("library/folder", path("Unplugged Drive/Visualis"));
        launch();
        m_location->setLiveCheck([] { return true; });

        QVERIFY2(m_location->useChosen(QUrl::fromLocalFile(moved)), qPrintable(m_location->report()));
        QCOMPARE(m_songs->folder(), moved);
        QCOMPARE(m_location->step(), LibraryLocation::Step::None);
    }

    // A restore closes the library for its last step, then opens it again. A folder chosen in
    // between would be remembered while the restore reopened the old library.
    void noChangeWhileARestoreRuns()
    {
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        auto *backup = m_engine->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup");
        auto *restore = m_engine->singletonInstance<LibraryRestore *>("Visualis.Ui", "LibraryRestore");
        const QString first = path("First");
        QVERIFY(location->use(first));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nSome lyrics\n"));
        QVERIFY(QDir().mkpath(path("Backups")));
        QVERIFY(backup->setFolder(QUrl::fromLocalFile(path("Backups"))));
        QTRY_VERIFY(!backup->checking());
        QVERIFY(backup->backUpNow());
        QTRY_VERIFY(!backup->running() && !backup->backups().isEmpty());
        QVERIFY(restore->inspect(backup->backups().first().toMap().value("path").toString()));
        QTRY_VERIFY(!restore->confirmation().isEmpty());

        QVERIFY(restore->restore());
        QVERIFY(restore->running());
        QVERIFY(!location->use(path("Second")));
        QVERIFY2(location->report().contains("restore"), qPrintable(location->report()));
        QTRY_VERIFY(!restore->running());
        QCOMPARE(m_songs->folder(), first);
        QCOMPARE(QSettings().value("library/folder").toString(), first);
        QVERIFY(!QFileInfo::exists(path("Second")));
    }

    void anEditTheBusyLibraryHoldsKeepsTheLibraryOpen()
    {
        const QString first = path("First");
        QVERIFY(m_location->use(first));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nSome lyrics\n"));
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        std::unique_ptr<SongEditor> editor(qobject_cast<SongEditor *>(component.create()));
        QVERIFY2(editor, qPrintable(component.errorString()));
        editor->setSongId(m_songs->selectedId());

        OtherProgram program(first);
        QVERIFY(program.holdWriteLock());
        editor->setBackgroundId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QVERIFY(!m_location->use(path("Second")));
        QCOMPARE(m_songs->folder(), first);
        QVERIFY2(m_location->report().contains("Amazing Grace"), qPrintable(m_location->report()));
        QVERIFY(program.releaseLock());
    }

    // A backup's database opened in place would be written to and lose its link to its media.
    void aBackupIsntOpenedInPlace()
    {
        const QString backup = path("Visualis Backups/2026-12-13 090000");
        QVERIFY(visualis::Library::open(backup).library);
        QFile manifest(QDir(backup).filePath("manifest.json"));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        manifest.close();
        launch();

        QVERIFY(!m_location->useChosen(QUrl::fromLocalFile(backup)));
        QVERIFY(!m_songs->library());
        QCOMPARE(m_location->step(), LibraryLocation::Step::ChooseLibrary);
        QVERIFY2(m_location->report().contains("is a backup, not a library"), qPrintable(m_location->report()));
        QVERIFY2(m_location->report().contains("Settings > Backup"), qPrintable(m_location->report()));

        // The folder that holds the backups: a library created in it would read as a backup that
        // can't be read, and stop old backups' media from being cleaned up.
        const QString backups = path("Visualis Backups");
        QVERIFY(!m_location->useChosen(QUrl::fromLocalFile(backups)));
        QVERIFY(!m_songs->library());
        QVERIFY(!QFileInfo::exists(backups + "/Visualis"));
        QVERIFY2(m_location->report().contains("holds backups"), qPrintable(m_location->report()));

        // The part a crashed backup left: a database with no manifest yet. The next backup deletes
        // it, so it must never become the open library.
        const QString leftover = backups + "/2026-12-14 090000.partial";
        QVERIFY(visualis::Library::open(leftover).library);
        QVERIFY(!m_location->useChosen(QUrl::fromLocalFile(leftover)));
        QVERIFY(!m_songs->library());
        QVERIFY2(m_location->report().contains("is a backup, not a library"), qPrintable(m_location->report()));

        // A backups folder with no finished backup yet, as after a first backup that was cancelled.
        const QString unfinished = path("Other Drive/Visualis Backups");
        QVERIFY(QDir().mkpath(unfinished + "/media"));
        QVERIFY(!m_location->useChosen(QUrl::fromLocalFile(unfinished)));
        QVERIFY(!QFileInfo::exists(unfinished + "/Visualis"));
    }

    void choosingTheOpenLibraryAgainChangesNothing()
    {
        const QString first = path("First");
        QVERIFY(m_location->use(first));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nSome lyrics\n"));
        QSignalSpy reopened(m_songs, &SongLibrary::libraryChanged);
        QVERIFY(m_location->use(first));
        QCOMPARE(reopened.count(), 0);
    }

    void whereAChosenFolderPutsTheLibrary()
    {
        const QString empty = path("Empty");
        QVERIFY(QDir().mkpath(empty));
        QCOMPARE(LibraryLocation::folderFor(empty), empty);

        const QString library = path("Library");
        QVERIFY(visualis::Library::open(library).library);
        QCOMPARE(LibraryLocation::folderFor(library), library);

        const QString documents = path("Documents");
        QVERIFY(QDir().mkpath(documents + "/Taxes"));
        QCOMPARE(LibraryLocation::folderFor(documents), documents + "/Visualis");

        // Finder leaves a hidden .DS_Store in a folder it showed. The folder still counts as empty.
        const QString shown = path("Shown in Finder");
        QVERIFY(QDir().mkpath(shown));
        QFile dsStore(QDir(shown).filePath(".DS_Store"));
        QVERIFY(dsStore.open(QIODevice::WriteOnly));
        dsStore.close();
        QCOMPARE(LibraryLocation::folderFor(shown), shown);
    }

    void finishingTheSetupEndsIt()
    {
        launch();
        QVERIFY(m_location->use(m_location->offeredFolder()));
        QCOMPARE(m_location->step(), LibraryLocation::Step::ChooseDisplays);
        QSignalSpy changed(m_location.get(), &LibraryLocation::stepChanged);
        m_location->finishSetup();
        QCOMPARE(m_location->step(), LibraryLocation::Step::None);
        QCOMPARE(changed.count(), 1);
    }

    // Start shows only on the displays step. Before a library is open, the setup can't end.
    void theSetupDoesntEndBeforeALibraryIsOpen()
    {
        launch();
        m_location->finishSetup();
        QCOMPARE(m_location->step(), LibraryLocation::Step::ChooseLibrary);
    }

    void aFailedFirstChoiceAsksAgain()
    {
        launch();
        const QString file = path("not a folder");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QVERIFY(!m_location->use(file));
        QCOMPARE(m_location->step(), LibraryLocation::Step::ChooseLibrary);
        QCOMPARE(m_songs->error(), QString());   // the setup's report says why, not a banner too
        QVERIFY(!m_location->report().isEmpty());
        QVERIFY(QSettings().value("library/folder").toString().isEmpty());
    }

    // An operator who moved the library can pick the folder above it. An empty library there would look as if
    // every song were gone (#630).
    void aWrongFolderForAMissingLibraryCreatesNothing_data()
    {
        QTest::addColumn<QString>("library");   // where the library is now, or "" for nowhere near
        QTest::addColumn<QString>("chosen");
        QTest::addColumn<QString>("named");     // the folder the report points to, or ""
        QTest::newRow("empty folder") << "" << "Church" << "";
        QTest::newRow("folder above the library") << "Church/Main Library" << "Church" << "Church/Main Library";
        QTest::newRow("two levels above it") << "Church/Media/Main Library" << "Church" << "";
    }
    void aWrongFolderForAMissingLibraryCreatesNothing()
    {
        QFETCH(QString, library);
        QFETCH(QString, chosen);
        QFETCH(QString, named);
        QVERIFY(QDir().mkpath(path(chosen)));
        if (!library.isEmpty())
            QVERIFY(visualis::Library::open(path(library)).library);
        QSettings().setValue("library/folder", path("Gone"));
        launch();
        const QStringList before = QDir(path(chosen)).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);

        QVERIFY(!m_location->useChosen(QUrl::fromLocalFile(path(chosen))));
        QCOMPARE(m_location->step(), LibraryLocation::Step::LibraryMissing);
        QVERIFY(!m_songs->library());
        QCOMPARE(QDir(path(chosen)).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), before);
        QCOMPARE(QSettings().value("library/folder").toString(), path("Gone"));
        QVERIFY2(m_location->report().contains("There's no library in " + path(chosen)), qPrintable(m_location->report()));
        QCOMPARE(m_location->report().contains("there's one in"), !named.isEmpty());
        if (!named.isEmpty())
            QVERIFY2(m_location->report().contains(path(named)), qPrintable(m_location->report()));
    }

    // Picking the folder above a library called Visualis has always opened that library.
    void theFolderAboveAMissingLibraryCalledVisualisOpensIt()
    {
        QVERIFY(visualis::Library::open(path("Church/Visualis")).library);
        QSettings().setValue("library/folder", path("Gone"));
        launch();
        QVERIFY(m_location->useChosen(QUrl::fromLocalFile(path("Church"))));
        QCOMPARE(m_songs->folder(), path("Church/Visualis"));
    }

    void theSetupStartsAnEmptyLibraryWhenItOffersTo()
    {
        QSettings().setValue("library/folder", path("Gone"));
        launch();
        QVERIFY(!m_location->offeredHoldsLibrary());
        QVERIFY(m_location->useOffered());
        QCOMPARE(m_songs->folder(), path("Visualis"));
        QCOMPARE(m_location->step(), LibraryLocation::Step::None);
    }

    // The offered library is moved or its folder is deleted while the setup is open.
    void anOfferedLibraryThatIsGoneIsntReplacedByAnEmptyOne()
    {
        QVERIFY(visualis::Library::open(path("Documents/Visualis")).library);
        QSettings().setValue("library/folder", path("Gone"));
        launch();
        QVERIFY(m_location->offeredHoldsLibrary());
        QVERIFY(QDir().rename(path("Documents/Visualis"), path("Moved")));

        QVERIFY(!m_location->useOffered());
        QVERIFY(!m_songs->library());
        QVERIFY(!QFileInfo::exists(path("Documents/Visualis")));
        QCOMPARE(m_location->step(), LibraryLocation::Step::LibraryMissing);
        QCOMPARE(m_location->offeredFolder(), path("Visualis"));
        QVERIFY(!m_location->offeredHoldsLibrary());
        QVERIFY2(m_location->report().contains(path("Documents/Visualis")), qPrintable(m_location->report()));
        QCOMPARE(QSettings().value("library/folder").toString(), path("Gone"));
    }

    // Every other way to an empty library is refused while one is missing, so the report has to say how to get
    // past a damaged one. An empty library is also what a backup is restored into.
    void aDamagedOfferedLibraryLeavesAWayToAnEmptyOne()
    {
        QVERIFY(makeDamagedLibrary(path("Visualis")));
        QSettings().setValue("library/folder", path("Gone"));
        launch();
        QVERIFY(!m_location->useOffered());
        QCOMPARE(m_location->step(), LibraryLocation::Step::LibraryMissing);
        QVERIFY2(m_location->report().contains("rename that folder in Finder"), qPrintable(m_location->report()));

        QVERIFY(QDir().rename(path("Visualis"), path("Visualis damaged")));
        QVERIFY(!m_location->useOffered());   // only a new offer
        QCOMPARE(m_location->offeredFolder(), path("Visualis"));
        QVERIFY(!m_location->offeredHoldsLibrary());
        QVERIFY(m_location->useOffered());
        QCOMPARE(m_songs->folder(), path("Visualis"));
        QVERIFY(QFileInfo::exists(visualis::Library::databasePath(path("Visualis damaged"))));
    }

    void anOfferedLibraryThatIsInUseKeepsItsName()
    {
        const auto elsewhere = visualis::Library::open(path("Visualis"));
        QVERIFY(elsewhere.library);
        QSettings().setValue("library/folder", path("Gone"));
        launch();
        QVERIFY(!m_location->useOffered());
        QVERIFY(!m_location->report().isEmpty());
        QVERIFY2(!m_location->report().contains("rename"), qPrintable(m_location->report()));
    }

    void choosingTheMissingLibrarysFolderEndsTheQuestion()
    {
        const QString moved = path("Moved");
        QVERIFY(visualis::Library::open(moved).library);
        QSettings().setValue("library/folder", path("Gone"));
        launch();
        QCOMPARE(m_location->step(), LibraryLocation::Step::LibraryMissing);

        QVERIFY(m_location->useChosen(QUrl::fromLocalFile(moved)));
        QCOMPARE(m_location->step(), LibraryLocation::Step::None);
        QCOMPARE(m_location->missingFolder(), QString());
        QCOMPARE(m_songs->folder(), moved);
    }

private:
    // Launches the way main.cpp does, with this test's folder as the home folder.
    void launch() { m_location->openAtLaunch(path("Visualis"), path("Documents/Visualis")); }
    static bool makeDamagedLibrary(const QString &folder)
    {
        QFile database(visualis::Library::databasePath(folder));
        return QDir().mkpath(folder) && database.open(QIODevice::WriteOnly) && database.write(QByteArray(8192, 'x')) == 8192;
    }
    QString path(const QString &relative) const { return QDir(m_base).filePath(relative); }

    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_base;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    std::unique_ptr<LibraryLocation> m_location;
};

QTEST_MAIN(LibraryLocationTest)
#include "tst_librarylocation.moc"

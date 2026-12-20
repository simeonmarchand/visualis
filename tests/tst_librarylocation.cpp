#include "library/library.h"
#include "library/librarylocation.h"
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

// Tests which folder the library opens from (#353): at launch, and when the operator chooses
// one in the first-run setup or in Settings.
class LibraryLocationTest : public QObject
{
    Q_OBJECT

private slots:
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
        const QString fallback = path("Documents/Visualis");
        m_location->openAtLaunch(fallback);
        QVERIFY(m_location->firstRun());
        QCOMPARE(m_location->defaultFolder(), fallback);
        QCOMPARE(m_location->missingFolder(), QString());
        QVERIFY(!m_songs->library());
        QCOMPARE(m_songs->error(), QString());   // no "couldn't be opened" banner behind the setup
        QVERIFY(!QFileInfo::exists(fallback));
    }

    void theRememberedFolderOpens()
    {
        const QString chosen = path("Church Library");
        QVERIFY(visualis::Library::open(chosen).library);
        QSettings().setValue("library/folder", chosen);

        m_location->openAtLaunch(path("Documents/Visualis"));
        QVERIFY(!m_location->firstRun());
        QCOMPARE(m_location->folder(), chosen);
        QVERIFY(m_songs->library());
        QCOMPARE(m_songs->folder(), chosen);
    }

    // A computer that ran Visualis before #353 has its library in the default folder.
    void aLibraryInTheDefaultFolderOpensAndIsRemembered()
    {
        const QString fallback = path("Documents/Visualis");
        QVERIFY(visualis::Library::open(fallback).library);

        m_location->openAtLaunch(fallback);
        QVERIFY(!m_location->firstRun());
        QCOMPARE(m_songs->folder(), fallback);
        QCOMPARE(QSettings().value("library/folder").toString(), fallback);
    }

    void aRememberedFolderThatsGoneIsAskedForNotCreated()
    {
        const QString gone = path("Unplugged Drive/Visualis");
        QSettings().setValue("library/folder", gone);

        m_location->openAtLaunch(path("Documents/Visualis"));
        QVERIFY(!m_location->firstRun());
        QCOMPARE(m_location->missingFolder(), gone);
        QVERIFY(!m_songs->library());
        QVERIFY(!QFileInfo::exists(gone));
        // Still the one this computer uses until another is chosen.
        QCOMPARE(QSettings().value("library/folder").toString(), gone);
    }

    void aChosenFolderOpensAndIsRemembered()
    {
        m_location->openAtLaunch(path("Documents/Visualis"));
        const QString chosen = path("Church Library");
        QSignalSpy remembered(m_location.get(), &LibraryLocation::folderChanged);

        QVERIFY(m_location->use(chosen));
        QCOMPARE(m_songs->folder(), chosen);
        QCOMPARE(m_location->folder(), chosen);
        QCOMPARE(remembered.count(), 1);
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
        QCOMPARE(m_location->folder(), first);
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
        QVERIFY2(m_location->report().contains("live"), qPrintable(m_location->report()));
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
        m_location->openAtLaunch(path("Documents/Visualis"));

        QVERIFY(!m_location->useChosen(QUrl::fromLocalFile(backup)));
        QVERIFY(!m_songs->library());
        QVERIFY(m_location->firstRun());
        QVERIFY2(m_location->report().contains("Settings > Backup"), qPrintable(m_location->report()));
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
    }

    void finishingTheSetupEndsIt()
    {
        m_location->openAtLaunch(path("Documents/Visualis"));
        QVERIFY(m_location->use(m_location->defaultFolder()));
        QVERIFY(m_location->firstRun());   // the displays come next
        QSignalSpy changed(m_location.get(), &LibraryLocation::setupChanged);
        m_location->finishSetup();
        QVERIFY(!m_location->firstRun());
        QCOMPARE(changed.count(), 1);
    }

    void choosingTheMissingLibrarysFolderEndsTheQuestion()
    {
        const QString moved = path("Moved");
        QVERIFY(visualis::Library::open(moved).library);
        QSettings().setValue("library/folder", path("Gone"));
        m_location->openAtLaunch(path("Documents/Visualis"));
        QVERIFY(!m_location->missingFolder().isEmpty());

        QVERIFY(m_location->useChosen(QUrl::fromLocalFile(moved)));
        QCOMPARE(m_location->missingFolder(), QString());
        QCOMPARE(m_songs->folder(), moved);
    }

private:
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

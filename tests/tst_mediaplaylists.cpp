#include "library/mediaplaylists.h"
#include "live/savedliststore.h"
#include "media/mediastore.h"
#include "operatorharness.h"

#include <QSemaphore>
#include <QSignalSpy>
#include <QThread>

#include <atomic>

using namespace visualis;

// Tests for the media playlists (#419) in the app: the edits the media pane makes, and importing
// files into a playlist. tst_mediapane has the pane's own tests.
class MediaPlaylistsTest : public LibraryHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_playlists = m_engine->singletonInstance<MediaPlaylists *>("Visualis.Ui", "MediaPlaylists");
        QVERIFY(m_playlists);
    }
    void cleanup() { m_engine.reset(); }

    void editsAreSavedInTheLibrary()
    {
        const QStringList files = importStills({"a.png", "b.png", "c.png"});
        const QString loops = m_playlists->add(" Loops ");
        const QString christmas = m_playlists->add("Christmas", {files[1]});
        QVERIFY(!loops.isEmpty() && !christmas.isEmpty());
        QVERIFY(m_playlists->addMedia(loops, {files[2], files[0]}));
        QVERIFY(m_playlists->addMedia(loops, {files[0], files[1], files[1]}));   // only b.png is new
        QVERIFY(m_playlists->rename(christmas, "Advent"));
        QCOMPARE(names(loops), (QStringList{"c.png", "a.png", "b.png"}));
        QVERIFY(m_playlists->removeMedia(loops, files[0]));
        QCOMPARE(names(loops), (QStringList{"c.png", "b.png"}));
        QCOMPARE(names(christmas), QStringList{"b.png"});
        QCOMPARE(media()->assets().size(), 3);   // the files themselves stay
        QVERIFY(m_playlists->report().isEmpty());

        const QVariantList saved = m_playlists->entries();
        QCOMPARE(saved, (QVariantList{QVariantMap{{"id", loops}, {"name", "Loops"}},
                                      QVariantMap{{"id", christmas}, {"name", "Advent"}}}));
        const QString folder = m_songs->library()->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QVERIFY(m_playlists->entries().isEmpty());
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_playlists->entries(), saved);
        QCOMPARE(names(loops), (QStringList{"c.png", "b.png"}));

        QVERIFY(m_playlists->remove(loops));
        QCOMPARE(m_playlists->entries().size(), 1);
        QVERIFY(m_playlists->mediaIn(loops).isEmpty());
    }

    void namesAreNeededAndUnique()
    {
        const QString loops = m_playlists->add("Loops");
        const QString other = m_playlists->add("Other");
        for (const QString &name : {QStringLiteral("  "), QStringLiteral("loops ")}) {
            QVERIFY(m_playlists->add(name).isEmpty());
            QVERIFY(!m_playlists->report().isEmpty());
            QVERIFY(!m_playlists->rename(other, name));
            QVERIFY(!m_playlists->report().isEmpty());
        }
        QVERIFY(m_playlists->report().contains("already"));
        QCOMPARE(m_playlists->entries().size(), 2);
        QVERIFY(m_playlists->rename(loops, "LOOPS"));   // its own name in capitals
        QVERIFY(m_playlists->report().isEmpty());
        QVERIFY(!m_playlists->rename("not-an-id", "A"));
        QVERIFY(!m_playlists->report().isEmpty());
    }

    void aFileMovesWithinItsPlaylist_data()
    {
        QTest::addColumn<int>("from");
        QTest::addColumn<int>("to");
        QTest::addColumn<QStringList>("order");
        QTest::newRow("later") << 0 << 2 << QStringList{"b.png", "c.png", "a.png", "d.png"};
        QTest::newRow("earlier") << 3 << 1 << QStringList{"a.png", "d.png", "b.png", "c.png"};
        QTest::newRow("to the start") << 2 << 0 << QStringList{"c.png", "a.png", "b.png", "d.png"};
        QTest::newRow("to the end") << 0 << 3 << QStringList{"b.png", "c.png", "d.png", "a.png"};
        QTest::newRow("before the start") << 1 << -1 << QStringList{"b.png", "a.png", "c.png", "d.png"};
        QTest::newRow("after the end") << 1 << 9 << QStringList{"a.png", "c.png", "d.png", "b.png"};
        QTest::newRow("where it is") << 1 << 1 << QStringList{"a.png", "b.png", "c.png", "d.png"};
    }
    void aFileMovesWithinItsPlaylist()
    {
        QFETCH(int, from);
        QFETCH(int, to);
        const QStringList files = importStills({"a.png", "b.png", "c.png", "d.png"});
        const QString loops = m_playlists->add("Loops", files);
        QVERIFY(m_playlists->moveMedia(loops, files[from], to));
        QTEST(names(loops), "order");
    }

    void movingAFileThatIsNotInThePlaylistIsRefused()
    {
        const QStringList files = importStills({"a.png", "b.png"});
        const QString loops = m_playlists->add("Loops", {files[0]});
        QVERIFY(!m_playlists->moveMedia(loops, files[1], 0));
        QVERIFY(!m_playlists->report().isEmpty());
        QCOMPARE(names(loops), QStringList{"a.png"});
    }

    void aBusyLibraryChangesNothing()
    {
        const QStringList files = importStills({"a.png", "b.png"});
        const QString loops = m_playlists->add("Loops", files);
        const int revision = m_playlists->revision();
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        const QList<std::function<bool()>> edits{
            [&] { return !m_playlists->add("More").isEmpty(); },
            [&] { return m_playlists->rename(loops, "More"); },
            [&] { return m_playlists->removeMedia(loops, files[0]); },
            [&] { return m_playlists->moveMedia(loops, files[0], 1); },
            [&] { return m_playlists->remove(loops); },
        };
        for (const auto &edit : edits) {
            m_playlists->clearReport();
            QVERIFY(!edit());
            QVERIFY2(m_playlists->report().contains("in use by another program"), qPrintable(m_playlists->report()));
        }
        QCOMPARE(m_playlists->revision(), revision);
        QCOMPARE(names(loops), (QStringList{"a.png", "b.png"}));
    }

    void aDamagedListIsReportedAndLeftAsItIs()
    {
        const QString setting = savedMediaPlaylists().setting;
        QVERIFY(m_songs->library()->setSetting(setting, "not json").ok());
        QVERIFY(m_playlists->add("Loops").isEmpty());
        QVERIFY(m_playlists->report().contains("couldn't be read"));
        QCOMPARE(m_songs->library()->setting(setting), QStringLiteral("not json"));
    }

    void theSearchFiltersAPlaylistAndKeepsItsOrder()
    {
        const QStringList files = importStills({"wave a.png", "cross.png", "wave b.png"});
        const QString loops = m_playlists->add("Loops", {files[2], files[1], files[0]});
        QCOMPARE(names(loops, "wave"), (QStringList{"wave b.png", "wave a.png"}));
    }

    void aDeletedFileLeavesEveryPlaylist()
    {
        const QStringList files = importStills({"a.png", "b.png"});
        const QString loops = m_playlists->add("Loops", files);
        const QString other = m_playlists->add("Other", {files[0]});
        QCOMPARE(m_playlists->namesWith(files[0]), (QStringList{"Loops", "Other"}));
        QCOMPARE(m_playlists->namesWith(files[1]), QStringList{"Loops"});
        QVERIFY(media()->removeAsset(files[0]));
        QCOMPARE(names(loops), QStringList{"b.png"});
        QCOMPARE(m_playlists->mediaIn(loops), QStringList{files[1]});
        QVERIFY(m_playlists->mediaIn(other).isEmpty());
    }

    // A deleted file's id stays in the stored playlist until the next edit to the playlist's files. Until
    // then, nothing shows or counts it.
    void aDeletedFilesIdIsDroppedByTheNextEdit()
    {
        const QStringList files = importStills({"a.png", "b.png", "c.png"});
        const QString loops = m_playlists->add("Loops", files);
        const auto stored = [this] {
            return loadSavedList(*m_songs->library(), savedMediaPlaylists()).items.value(0).media.size();
        };
        QVERIFY(media()->removeAsset(files[0]));
        QCOMPARE(names(loops), (QStringList{"b.png", "c.png"}));
        QCOMPARE(m_playlists->mediaIn(loops).size(), 2);
        QCOMPARE(stored(), 3);

        QVERIFY(m_playlists->moveMedia(loops, files[1], 1));   // the position among the files shown
        QCOMPARE(m_playlists->mediaIn(loops), (QStringList{files[2], files[1]}));
        QCOMPARE(stored(), 2);
        QVERIFY(!m_playlists->addMedia(loops, {files[0]}));
        QVERIFY(!m_playlists->report().isEmpty());
        QCOMPARE(stored(), 2);
    }

    // A library that a newer version saved. This version can't read how it stored the files, and must not
    // lose them in an edit to any playlist.
    void anEditKeepsWhatANewerVersionStored()
    {
        const QString files = importStills({"a.png"})[0];
        const QString setting = savedMediaPlaylists().setting;
        const QString newer = R"([{"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10","media":[{"id":"%1","seconds":5}],"name":"Loops"},)"
                              R"({"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a11","media":{"files":["%1"]},"name":"Newer"}])";
        QVERIFY(m_songs->library()->setSetting(setting, newer.arg(files)).ok());
        m_songs->notifyItemsImported();
        const QString other = m_playlists->add("Other");
        QVERIFY(m_playlists->rename("6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10", "Backgrounds"));
        QVERIFY(m_playlists->remove(other));
        QCOMPARE(m_songs->library()->setting(setting), newer.arg(files).replace("Loops", "Backgrounds"));
    }

    // An import or another program can change the list while the app shows it.
    void anEditKeepsWhatWasAddedMeanwhile()
    {
        const QString loops = m_playlists->add("Loops");
        const MediaPlaylist imported{QUuid::createUuid(), "Imported", {}, {}};
        QVERIFY(addToSavedList(*m_songs->library(), savedMediaPlaylists(), {imported}).error.isEmpty());
        QVERIFY(m_playlists->rename(loops, "Backgrounds"));
        QCOMPARE(m_playlists->entries().size(), 2);
        QCOMPARE(m_playlists->entries()[1].toMap().value("name").toString(), QStringLiteral("Imported"));
    }

    void theMenuListsThePlaylistsAFileCanBeAddedTo()
    {
        const QStringList files = importStills({"a.png"});
        m_playlists->add("Loops", files);
        const QString other = m_playlists->add("Other");
        QCOMPARE(m_playlists->entriesWithout(files[0]), (QVariantList{QVariantMap{{"id", other}, {"name", "Other"}}}));
    }

    // The import reads a folder's files in name order. It adds a file once, even if the library already had
    // it or the folder has it twice.
    void anImportFillsThePlaylistInOrder()
    {
        const QStringList before = importStills({"z.png", "own.png"});
        const QString loops = m_playlists->add("Loops", {before[0]});
        QTemporaryDir in;
        writeStill(in.filePath("a.png"), Qt::darkRed);
        writeStill(in.filePath("b.png"), QColor::fromHsv(40, 255, 255));   // own.png's content
        writeStill(in.filePath("c.png"), Qt::darkGreen);
        writeStill(in.filePath("d.png"), Qt::darkRed);   // a.png's content
        QFile bad(in.filePath("e.png"));
        QVERIFY(bad.open(QIODevice::WriteOnly) && bad.write("not an image") > 0);
        bad.close();
        const int revision = m_playlists->revision();
        QVERIFY(importInto(loops, in.path()));
        QCOMPARE(names(loops), (QStringList{"z.png", "a.png", "own.png", "c.png"}));
        QCOMPARE(m_playlists->revision(), revision + 1);   // added at once, so the grid rebuilds once
        // The line comes before the skipped files, because the pane shows only the report's first lines.
        QVERIFY2(media()->report().startsWith("Imported 2 files.\nAdded 3 files to the playlist \"Loops\".\nSkipped"),
                 qPrintable(media()->report()));
    }

    void anImportOfFilesTheLibraryHasSaysTheyWereAdded()
    {
        importStills({"own.png"});
        const QString loops = m_playlists->add("Loops");
        QTemporaryDir in;
        writeStill(in.filePath("a.png"), QColor::fromHsv(0, 255, 255));   // own.png's content
        QVERIFY(importInto(loops, in.path()));
        QCOMPARE(names(loops), QStringList{"own.png"});
        QVERIFY2(media()->report().startsWith("Imported 0 files.\nAdded 1 file to the playlist \"Loops\"."),
                 qPrintable(media()->report()));
        QVERIFY(importInto(loops, in.path()));
        QCOMPARE(names(loops), QStringList{"own.png"});
        QVERIFY2(media()->report().startsWith("Imported 0 files.\nAlready in the playlist \"Loops\"."),
                 qPrintable(media()->report()));
    }

    void anImportWhosePlaylistWasDeletedSaysWhereTheFilesAre()
    {
        const QString loops = m_playlists->add("Loops");
        QTemporaryDir in;
        writeStill(in.filePath("a.png"), Qt::darkRed);
        media()->setWorkerPause([] { QThread::msleep(200); });
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(m_playlists->importFiles(loops, {QUrl::fromLocalFile(in.path())}));
        QVERIFY(m_playlists->remove(loops));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(media()->assets().size(), 1);
        QVERIFY2(media()->report().startsWith("Imported 1 files."), qPrintable(media()->report()));
        QVERIFY2(media()->report().contains("in All Media, but not in the playlist \"Loops\""), qPrintable(media()->report()));
        QVERIFY(m_playlists->report().isEmpty());   // the import's report says it
    }

    void aStoppedImportAddsWhatWasSaved()
    {
        const QString loops = m_playlists->add("Loops");
        QTemporaryDir in;
        writeStill(in.filePath("a.png"), Qt::darkRed);
        writeStill(in.filePath("b.png"), Qt::darkGreen);
        QSemaphore second;
        std::atomic_int read = 0;
        std::atomic_bool resumed = false;
        media()->setWorkerPause([&] {
            if (++read == 2) {
                second.acquire();
                resumed = true;
            }
        });
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(m_playlists->importFiles(loops, {QUrl::fromLocalFile(in.path())}));
        // Stopping before the worker reads the second file would end it without the pause.
        const bool saved = QTest::qWaitFor([&] { return media()->assets().size() == 1 && read == 2; }, 10'000);
        media()->setAbandonAfter(0);   // the second file never finishes
        media()->stopImport();
        const bool ended = finished.wait(10'000);
        second.release();
        QTRY_VERIFY(resumed);   // the abandoned worker uses this function's variables until then
        QVERIFY(saved && ended);
        QCOMPARE(names(loops), QStringList{"a.png"});
        QTest::qWait(50);   // the abandoned thread deletes itself
    }

    // Opening another library discards the rest of the import, so nothing is added to that library's playlists.
    void anImportEndedByOpeningAnotherLibraryFillsNothing()
    {
        const QString loops = m_playlists->add("Loops");
        const QString saved = m_songs->library()->setting(savedMediaPlaylists().setting);
        const QString other = m_dir.filePath(QString::number(++m_libraries));
        QVERIFY(Library::open(other).library->setSetting(savedMediaPlaylists().setting, saved).ok());
        QTemporaryDir in;
        writeStill(in.filePath("a.png"), Qt::darkRed);
        media()->setWorkerPause([] { QThread::msleep(200); });
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(m_playlists->importFiles(loops, {QUrl::fromLocalFile(in.path())}));
        QVERIFY(m_songs->openLibrary(other));
        QVERIFY(finished.count() > 0 || finished.wait(10'000));
        QVERIFY(m_playlists->mediaIn(loops).isEmpty());
        QCOMPARE(m_playlists->entries().size(), 1);
    }

private:
    static void writeStill(const QString &file, const QColor &color)
    {
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(color);
        if (!image.save(file))
            qFatal("couldn't write %s", qPrintable(file));
    }
    bool importInto(const QString &playlist, const QString &folder)
    {
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        return m_playlists->importFiles(playlist, {QUrl::fromLocalFile(folder)}) && finished.wait(10'000);
    }
    QStringList importStills(const QStringList &fileNames)
    {
        QStringList ids;
        for (const QString &name : fileNames)
            ids << importStill(name, QColor::fromHsv(int(ids.size()) * 40, 255, 255));   // one file per color
        return ids;
    }
    // Returns the files the pane shows for the playlist.
    QStringList names(const QString &playlist, const QString &search = {}) const
    {
        QStringList out;
        for (const QVariant &asset : media()->assetsIn(m_playlists->mediaIn(playlist), search))
            out << asset.toMap().value("name").toString();
        return out;
    }

    MediaPlaylists *m_playlists = nullptr;
};

QTEST_MAIN(MediaPlaylistsTest)
#include "tst_mediaplaylists.moc"

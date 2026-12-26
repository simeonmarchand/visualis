#include "library/library.h"
#include "library/libraryexporter.h"
#include "library/songeditor.h"
#include "library/songlibrary.h"
#include "library/templateeditor.h"
#include "otherprogram.h"
#include "live/songusagestore.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/templatestore.h"

#include <QDir>
#include <QFileInfo>
#include <QThread>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <memory>

#include "testbuild.h"

using namespace visualis;

namespace {

void waitUntilStopped(const std::atomic_bool &stop)
{
    QDeadlineTimer deadline(10'000);
    while (!stop && !deadline.hasExpired())
        QThread::msleep(5);
}

} // namespace

// Tests exporting the open library the way File > Export Library… starts it (#352).
// tst_libraryexport tests what an export contains.
class LibraryExporterTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_folder = m_dir.filePath(QString::number(++m_n));
        m_exports = m_dir.filePath(QString::number(m_n) + "-exports");
        QVERIFY(QDir().mkpath(m_exports));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(m_folder));
        m_exporter = std::make_unique<LibraryExporter>(m_songs);
    }

    void cleanup()
    {
        m_exporter.reset();
        m_engine.reset();
    }

    void exportToExportsTheOpenLibraryAndReports()
    {
        Song song;
        song.title = QStringLiteral("Amazing Grace");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("line")}}};
        QVERIFY(SongStore(*m_songs->library()).saveAlone(song, Library::Transaction::Lock::Wait).ok);
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QVERIFY(addSongUsage(*m_songs->library(), {{QUuid::createUuid(), now, now, now.date(), {},
                                                    {.id = song.id, .title = song.title}}}).ok());

        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QVERIFY(m_exporter->running());
        QTRY_VERIFY(!m_exporter->running());

        QCOMPARE(m_exporter->status(), LibraryExporter::Status::Done);
        const QStringList made = QDir(m_exports).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QCOMPARE(made.size(), 1);
        QCOMPARE(m_exporter->folder(), QDir(m_exports).filePath(made.first()));
        QVERIFY(QFileInfo::exists(m_exporter->folder() + "/songs/Amazing Grace.visualis-song.json"));
        QVERIFY2(m_exporter->report().startsWith(QStringLiteral("Exported 1 song, 0 services, 0 templates, "
                                                                "0 presentations, 0 media files, 0 media playlists, "
                                                                "0 stage messages, 0 props, 0 macros, 0 stage timers, 4 slide labels and 1 song usage entry.")),
                 qPrintable(m_exporter->report()));
    }

    void aSecondExportWaitsForTheFirst()
    {
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QVERIFY(!m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QTRY_VERIFY(!m_exporter->running());
    }

    void aMissingFolderFailsWithAReport()
    {
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_dir.filePath("Unplugged Drive"))));
        QTRY_VERIFY(!m_exporter->running());
        QCOMPARE(m_exporter->status(), LibraryExporter::Status::Failed);
        QVERIFY2(m_exporter->report().startsWith(QStringLiteral("The export failed: ")), qPrintable(m_exporter->report()));
        QVERIFY(m_exporter->folder().isEmpty());
    }

    void cancelStopsTheExportAndLeavesNothing()
    {
        // The worker waits until the export is stopped, so it can't finish first.
        m_exporter->setBeforeExport(waitUntilStopped);
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        m_exporter->cancel();
        QTRY_VERIFY(!m_exporter->running());

        QCOMPARE(m_exporter->status(), LibraryExporter::Status::Cancelled);
        QCOMPARE(m_exporter->report(), QStringLiteral("The export was cancelled."));
        QVERIFY(m_exporter->folder().isEmpty());
        QCOMPARE(QDir(m_exports).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
    }

    // Quitting kills a worker that is still running, and with it the cleanup of its .partial
    // folder, so the exporter stops the export and waits for it.
    void quittingStopsTheExportAndWaitsForItsCleanup()
    {
        std::atomic_bool workerDone = false;
        m_exporter->setBeforeExport([&workerDone](const std::atomic_bool &stop) {
            waitUntilStopped(stop);
            QThread::msleep(300);   // still cleaning up when the exporter would have returned
            workerDone = true;
        });
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        m_exporter.reset();

        QVERIFY(workerDone);
        QCOMPARE(QDir(m_exports).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
    }

    // #430. The report names only the kinds that were exported, and says how to import them.
    void exportItemExportsOneItemAndReportsOnlyWhatItWrote()
    {
        Template lyrics = builtInLyricsTemplate();
        lyrics.id = QUuid();
        lyrics.name = QStringLiteral("Lyrics");
        QVERIFY(TemplateStore(*m_songs->library()).save(lyrics, TemplateStore::Lock::Wait).ok);
        const Song grace = addSong("Amazing Grace", lyrics.id);
        const Song holy = addSong("Holy, Holy, Holy");
        addSong("Not in the service");
        Service sunday;
        sunday.title = QStringLiteral("Sunday");
        for (const Song &song : {grace, holy}) {
            ServiceItem item;
            item.kind = ServiceItem::Kind::Song;
            item.title = song.title;
            item.ref = song.id;
            sunday.items << item;
        }
        QVERIFY(ServiceStore(*m_songs->library()).save(sunday, Library::Transaction::Lock::Wait).ok);

        QVERIFY(m_exporter->exportItem(ExportItem::Kind::Service, sunday.id.toString(QUuid::WithoutBraces), "Sunday",
                                       QUrl::fromLocalFile(m_exports)));
        QCOMPARE(m_exporter->title(), QStringLiteral("Exporting the service"));
        QTRY_VERIFY(!m_exporter->running());

        QCOMPARE(m_exporter->status(), LibraryExporter::Status::Done);
        QVERIFY2(QFileInfo(m_exporter->folder()).fileName().startsWith("Visualis Service Sunday "), qPrintable(m_exporter->folder()));
        QCOMPARE(m_exporter->report(),
                 QStringLiteral("Exported 1 service, 2 songs and 1 template.\n"
                                "To add it to another library, choose File > Import Library… there and pick the folder \"%1\".")
                     .arg(QFileInfo(m_exporter->folder()).fileName()));
    }

    void exportItemReportsWhatCouldntBeExported()
    {
        const Song song = addSong("Amazing Grace", QUuid::createUuid());
        QVERIFY(exportSong(song));
        QTRY_VERIFY(!m_exporter->running());

        QCOMPARE(m_exporter->status(), LibraryExporter::Status::Done);
        QCOMPARE(m_exporter->report(),
                 QStringLiteral("Exported 1 song.\n"
                                "To add it to another library, choose File > Import Library… there and pick the folder \"%1\".\n"
                                "Some things weren't exported:\n"
                                "Song \"Amazing Grace\": its template is no longer in the library, or can't be read")
                     .arg(QFileInfo(m_exporter->folder()).fileName()));
    }

    void exportingAnItemDeletedMeanwhileFailsAndNamesIt()
    {
        const Song song = addSong("Amazing Grace");
        QVERIFY(SongStore(*m_songs->library()).remove(song.id).ok);
        QVERIFY(exportSong(song));
        QTRY_VERIFY(!m_exporter->running());

        QCOMPARE(m_exporter->status(), LibraryExporter::Status::Failed);
        QCOMPARE(m_exporter->report(), QStringLiteral("The export failed: the song \"Amazing Grace\" is no longer in the "
                                                      "library, or can't be read"));
        QVERIFY(m_exporter->folder().isEmpty());
        QCOMPARE(QDir(m_exports).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
    }

    void oneExportRunsAtATimeWholeOrSingle()
    {
        const Song song = addSong("Amazing Grace");
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QVERIFY(!exportSong(song));
        QCOMPARE(m_exporter->title(), QStringLiteral("Exporting the library"));   // the refused export changed nothing
        QTRY_VERIFY(!m_exporter->running());

        QVERIFY(exportSong(song));
        QVERIFY(!m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QTRY_VERIFY(!m_exporter->running());
        QCOMPARE(m_exporter->title(), QStringLiteral("Song exported"));
    }

    // #613. While the dialog is hidden, the banner has one line for the export. If the export failed or left
    // something out, the line asks the operator to look at the report. If the operator cancelled the export, it
    // doesn't ask.
    void theSummaryAsksForALookIfSomethingWentWrong()
    {
        QVERIFY(!m_exporter->needsLook());   // no export yet
        m_exporter->setBeforeExport(waitUntilStopped);
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QCOMPARE(m_exporter->summary(),
                 QStringLiteral("Exporting the library: Writing songs, services, templates, presentations and media."));
        QVERIFY(!m_exporter->needsLook());
        m_exporter->cancel();
        QTRY_VERIFY(!m_exporter->running());
        QCOMPARE(m_exporter->summary(), QStringLiteral("Export cancelled."));
        QVERIFY(!m_exporter->needsLook());
        m_exporter->setBeforeExport({});

        QVERIFY(exportSong(addSong("Amazing Grace")));
        QCOMPARE(m_exporter->summary(), QStringLiteral("Exporting the song: Writing the song and what it uses."));
        QTRY_VERIFY(!m_exporter->running());
        QCOMPARE(m_exporter->summary(), QStringLiteral("Song exported."));
        QVERIFY(!m_exporter->needsLook());

        QVERIFY(exportSong(addSong("Holy, Holy, Holy", QUuid::createUuid())));   // its template is gone
        QTRY_VERIFY(!m_exporter->running());
        QCOMPARE(m_exporter->summary(), QStringLiteral("Song exported, but some things weren't exported. See Details."));
        QVERIFY(m_exporter->needsLook());

        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_dir.filePath("Unplugged Drive"))));
        QTRY_VERIFY(!m_exporter->running());
        QCOMPARE(m_exporter->summary(), QStringLiteral("Export failed. See Details."));
        QVERIFY(m_exporter->needsLook());
    }

    // The editors keep an edit that a busy library didn't save. The report names its song and template.
    void editsABusyLibraryDidntTakeAreReported()
    {
        const Song song = addSong("Amazing Grace");
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\nimport Visualis.Ui\nItem {\n"
                          "property SongEditor song: SongEditor {}\n"
                          "property TemplateEditor tmpl: TemplateEditor {}\n}", {});
        const std::unique_ptr<QObject> editors(component.create());
        QVERIFY2(editors, qPrintable(component.errorString()));
        auto *songEditor = editors->property("song").value<SongEditor *>();
        auto *templateEditor = editors->property("tmpl").value<TemplateEditor *>();
        songEditor->setSongId(song.id.toString(QUuid::WithoutBraces));
        QVERIFY(!templateEditor->duplicate().isEmpty());
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QTRY_VERIFY(!m_exporter->running());
        QVERIFY2(!m_exporter->report().contains("aren't saved yet"), qPrintable(m_exporter->report()));

        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        songEditor->setTitle("New title");
        templateEditor->rename("New name");
        templateEditor->flush();
        QVERIFY(m_exporter->exportTo(QUrl::fromLocalFile(m_exports)));
        QTRY_VERIFY(!m_exporter->running());

        QVERIFY2(m_exporter->report().endsWith("Some things weren't exported:\n"
                                               "Song \"New title\": the latest changes aren't saved yet\n"
                                               "Template \"New name\": the latest changes aren't saved yet"),
                 qPrintable(m_exporter->report()));
    }

    void onlyALocalFolderCanBeChosen()
    {
        QVERIFY(!m_exporter->exportTo(QUrl(QStringLiteral("https://example.com/library"))));
        QCOMPARE(m_exporter->status(), LibraryExporter::Status::Idle);
    }

    void nothingStartsWithoutALibrary()
    {
        LibraryExporter none(nullptr);
        QVERIFY(!none.exportTo(QUrl::fromLocalFile(m_exports)));
        QVERIFY(!none.running());
    }

private:
    Song addSong(const QString &title, const QUuid &tmpl = {})
    {
        Song song;
        song.title = title;
        song.defaultTemplate = tmpl;
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("line")}}};
        SongStore(*m_songs->library()).saveAlone(song, Library::Transaction::Lock::Wait);
        return song;
    }
    bool exportSong(const Song &song)
    {
        return m_exporter->exportItem(ExportItem::Kind::Song, song.id.toString(QUuid::WithoutBraces), song.title,
                                      QUrl::fromLocalFile(m_exports));
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_folder;
    QString m_exports;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    std::unique_ptr<LibraryExporter> m_exporter;
};

QTEST_MAIN(LibraryExporterTest)
#include "tst_libraryexporter.moc"

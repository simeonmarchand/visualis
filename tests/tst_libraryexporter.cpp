#include "library/library.h"
#include "library/libraryexporter.h"
#include "library/songlibrary.h"
#include "live/songusagestore.h"
#include "song/songstore.h"

#include <QDir>
#include <QFileInfo>
#include <QThread>
#include <QQmlApplicationEngine>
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

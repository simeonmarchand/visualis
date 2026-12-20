#include "library/library.h"
#include "library/libraryexport.h"
#include "library/libraryimporter.h"
#include "library/songlibrary.h"
#include "song/songstore.h"

#include <QDir>
#include <QQmlApplicationEngine>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtTest>

#include <memory>

using namespace visualis;

namespace {

void waitUntilStopped(const std::atomic_bool &stop)
{
    QDeadlineTimer deadline(10'000);
    while (!stop && !deadline.hasExpired())
        QThread::msleep(5);
}

QStringList titles(const QVariantList &songs)
{
    QStringList out;
    for (const QVariant &s : songs)
        out << s.toMap().value("title").toString();
    return out;
}

} // namespace

// Tests importing an export into the open library the way File > Import Library… starts it
// (#540). tst_libraryimport tests what an import adds.
class LibraryImporterTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // An export of another library with one song.
        const QString other = m_dir.filePath("other");
        std::unique_ptr<Library> library = Library::open(other).library;
        QVERIFY(library);
        Song song;
        song.title = QStringLiteral("Imported Hymn");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("line")}}};
        QVERIFY(SongStore(*library).saveAlone(song, Library::Transaction::Lock::Wait).ok);
        QVERIFY(QDir().mkpath(m_dir.filePath("exports")));
        const LibraryExportResult exported = exportLibrary(library->databasePath(), library->mediaPath(),
                                                           m_dir.filePath("exports"), QDateTime::currentDateTimeUtc());
        QVERIFY2(exported.ok(), qPrintable(exported.error));
        m_export = QUrl::fromLocalFile(exported.folder);
    }

    void init()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))));
        m_importer = std::make_unique<LibraryImporter>(m_songs);
    }

    void cleanup()
    {
        m_importer.reset();
        m_engine.reset();
    }

    void importFromAddsTheExportAndTheSongListShowsIt()
    {
        QVERIFY(m_importer->importFrom(m_export));
        QVERIFY(m_importer->running());
        QVERIFY(!m_importer->importFrom(m_export));   // one at a time
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Done);
        QCOMPARE(m_importer->report(), QStringLiteral("Added 1 song, 0 services, 0 templates, 0 presentations and "
                                                      "0 media files to this library."));
        QCOMPARE(titles(m_songs->songs()), QStringList{"Imported Hymn"});
    }

    void importingAgainReportsWhatWasAlreadyThere()
    {
        QVERIFY(m_importer->importFrom(m_export));
        QTRY_VERIFY(!m_importer->running());
        QVERIFY(m_importer->importFrom(m_export));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->report(),
                 QStringLiteral("Added 0 songs, 0 services, 0 templates, 0 presentations and 0 media files to this library.\n"
                                "Already in this library, so left as they are: 1 song, 0 services, 0 templates, "
                                "0 presentations and 0 media files."));
        QCOMPARE(titles(m_songs->songs()), QStringList{"Imported Hymn"});
    }

    void aFolderThatIsntAnExportFailsWithAReport()
    {
        QVERIFY(m_importer->importFrom(QUrl::fromLocalFile(m_dir.filePath("exports"))));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Failed);
        QVERIFY2(m_importer->report().startsWith(QStringLiteral("The import failed: ")), qPrintable(m_importer->report()));
    }

    void cancelWhileReadingAddsNothing()
    {
        m_importer->setBeforeRead(waitUntilStopped);
        QVERIFY(m_importer->importFrom(m_export));
        m_importer->cancel();
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Cancelled);
        QVERIFY(m_songs->songs().isEmpty());
    }

    void openingAnotherLibraryEndsTheImportWithoutWritingToIt()
    {
        m_importer->setBeforeRead(waitUntilStopped);
        QVERIFY(m_importer->importFrom(m_export));

        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Cancelled);
        QVERIFY(m_songs->songs().isEmpty());
    }

    void nothingStartsWithoutALibraryOrALocalFolder()
    {
        QVERIFY(!m_importer->importFrom(QUrl(QStringLiteral("https://example.com/export"))));
        LibraryImporter none(nullptr);
        QVERIFY(!none.importFrom(m_export));
        QCOMPARE(none.status(), LibraryImporter::Status::Idle);
    }

private:
    QTemporaryDir m_dir;
    int m_n = 0;
    QUrl m_export;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    std::unique_ptr<LibraryImporter> m_importer;
};

QTEST_MAIN(LibraryImporterTest)
#include "tst_libraryimporter.moc"

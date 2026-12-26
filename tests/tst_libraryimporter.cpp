#include "library/library.h"
#include "library/libraryexport.h"
#include "library/libraryimporter.h"
#include "library/medialibrary.h"
#include "library/presentationlibrary.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/songusagestore.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/templatestore.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QQmlApplicationEngine>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtTest>

#include <memory>

#include "testbuild.h"

using namespace visualis;

namespace {

// How the report starts when opening another library, or restoring this one, ended the import.
const QString kStoppedByLibraryChange = QStringLiteral("The import stopped because another library was opened");

void waitUntilStopped(const std::atomic_bool &stop)
{
    QDeadlineTimer deadline(10'000);
    while (!stop && !deadline.hasExpired())
        QThread::msleep(5);
}

// The values of `key` in a list's entries.
QStringList values(const QVariantList &list, const char *key = "title")
{
    QStringList out;
    for (const QVariant &entry : list)
        out << entry.toMap().value(QString::fromLatin1(key)).toString();
    return out;
}

QStringList titles(const QVariantList &songs)
{
    return values(songs);
}

// Writes `bytes` into the library's media folder under its hash and returns the file's name there.
QString addMediaFile(const Library &library, const QByteArray &bytes, const QString &extension, QString *hash)
{
    *hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    const QString file = mediaFileFor(*hash, extension);
    const QString path = library.mediaPath() + u'/' + file;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
        return {};
    return file;
}

QByteArray png(Qt::GlobalColor color)
{
    QImage image(16, 9, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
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
        allowForLowPriorityThreads();

        // An export of another library that has one song and one use of it.
        const QString other = m_dir.filePath("other");
        std::unique_ptr<Library> library = Library::open(other).library;
        QVERIFY(library);
        Song song;
        song.title = QStringLiteral("Imported Hymn");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("line")}}};
        QVERIFY(SongStore(*library).saveAlone(song, Library::Transaction::Lock::Wait).ok);
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QVERIFY(addSongUsage(*library, {{QUuid::createUuid(), now, now, now.date(), {},
                                         {.id = song.id, .title = song.title}}}).ok());
        QVERIFY(QDir().mkpath(m_dir.filePath("exports")));
        const LibraryExportResult exported = exportLibrary(library->databasePath(), library->mediaPath(),
                                                           m_dir.filePath("exports"), QDateTime::currentDateTimeUtc());
        QVERIFY2(exported.ok(), qPrintable(exported.error));
        m_export = QUrl::fromLocalFile(exported.folder);

        // An export of a library with one item of every other kind.
        std::unique_ptr<Library> full = Library::open(m_dir.filePath("full")).library;
        QVERIFY(full);
        MediaAsset snow;
        snow.file = addMediaFile(*full, png(Qt::white), QStringLiteral("png"), &snow.contentHash);
        snow.originalName = QStringLiteral("Snow.png");
        snow.width = 16;
        snow.height = 9;
        QVERIFY(MediaStore(*full).save(snow).ok);
        Template tmpl = builtInLyricsTemplate();
        tmpl.id = QUuid();
        tmpl.name = QStringLiteral("Christmas Lyrics");
        QVERIFY(TemplateStore(*full).save(tmpl, TemplateStore::Lock::Wait).ok);
        Presentation deck;
        deck.title = QStringLiteral("Advent 3");
        PresentationSlide slide;
        slide.file = addMediaFile(*full, png(Qt::blue), QStringLiteral("png"), &slide.contentHash);
        slide.size = QSize(16, 9);
        deck.slides = {slide};
        {
            Library::Transaction tx(*full);
            QVERIFY(PresentationStore(*full).write(deck).isEmpty());
            QVERIFY(tx.commit().isEmpty());
        }
        Service service;
        service.title = QStringLiteral("Christmas Eve");
        service.date = QDate(2026, 12, 24);
        QVERIFY(ServiceStore(*full).save(service, Library::Transaction::Lock::Wait).ok);
        const LibraryExportResult fullExport = exportLibrary(full->databasePath(), full->mediaPath(),
                                                             m_dir.filePath("exports"), QDateTime::currentDateTimeUtc());
        QVERIFY2(fullExport.ok(), qPrintable(fullExport.error));
        m_fullExport = QUrl::fromLocalFile(fullExport.folder);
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
        QCOMPARE(m_importer->report(), QStringLiteral("Added 1 song, 0 services, 0 templates, 0 presentations, "
                                                      "0 media files, 0 media playlists, 0 stage messages, 0 props, 0 macros, 0 stage timers, 0 slide labels and "
                                                      "1 song usage entry to this library."));
        QCOMPARE(titles(m_songs->songs()), QStringList{"Imported Hymn"});
        QVERIFY(!m_importer->hasProblems());
        QVERIFY(!m_importer->hasWarnings());
    }

    // An export that a Finder copy cut short still imports what it has, and says what's missing,
    // so a hidden import's banner can say so too.
    void aPartlyCopiedExportEndsWithProblems()
    {
        QUrl partial;
        const QString copy = m_dir.filePath("partial");
        QVERIFY(QDir().mkpath(copy));
        {
            std::unique_ptr<Library> other = Library::open(m_dir.filePath("other")).library;
            QVERIFY(other);
            const LibraryExportResult exported = exportLibrary(other->databasePath(), other->mediaPath(), copy,
                                                               QDateTime::currentDateTimeUtc());
            QVERIFY2(exported.ok(), qPrintable(exported.error));
            QVERIFY(QFile::remove(exported.folder + "/songs/Imported Hymn.visualis-song.json"));
            partial = QUrl::fromLocalFile(exported.folder);
        }

        QVERIFY(m_importer->importFrom(partial));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Done);
        QVERIFY(m_importer->hasProblems());
        QVERIFY2(m_importer->report().contains("may not have been copied whole"), qPrintable(m_importer->report()));
    }

    // Each list read before the import shows the imported item after it, and says that it changed.
    void anImportRefreshesEveryList()
    {
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        auto *presentations = m_engine->singletonInstance<PresentationLibrary *>("Visualis.Ui", "PresentationLibrary");
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(services && media && presentations && templates);
        QVERIFY(media->assets().isEmpty());
        QVERIFY(presentations->presentations().isEmpty());
        QVERIFY(!values(templates->entries(), "name").contains("Christmas Lyrics"));
        QSignalSpy servicesChanged(services, &ServiceList::servicesChanged);
        QSignalSpy assetsChanged(media, &MediaLibrary::assetsChanged);
        QSignalSpy presentationsChanged(presentations, &PresentationLibrary::presentationsChanged);
        QSignalSpy templatesChanged(templates, &TemplateLibrary::entriesChanged);

        QVERIFY(m_importer->importFrom(m_fullExport));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Done);
        QVERIFY(servicesChanged.count() > 0);
        QCOMPARE(values(services->services()), QStringList{"Christmas Eve"});
        QVERIFY(assetsChanged.count() > 0);
        QCOMPARE(values(media->assets(), "name"), QStringList{"Snow.png"});
        QVERIFY(presentationsChanged.count() > 0);
        QCOMPARE(values(presentations->presentations()), QStringList{"Advent 3"});
        QVERIFY(templatesChanged.count() > 0);
        QVERIFY(values(templates->entries(), "name").contains("Christmas Lyrics"));
    }

    void importingAgainReportsWhatWasAlreadyThere()
    {
        QVERIFY(m_importer->importFrom(m_export));
        QTRY_VERIFY(!m_importer->running());
        QVERIFY(m_importer->importFrom(m_export));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->report(),
                 QStringLiteral("Added 0 songs, 0 services, 0 templates, 0 presentations, 0 media files, 0 media playlists, "
                                "0 stage messages, 0 props, 0 macros, 0 stage timers, 0 slide labels and 0 song usage entries to this library.\n"
                                "Already in this library, so left as they are: 1 song, 0 services, 0 templates, "
                                "0 presentations, 0 media files, 0 media playlists, 0 stage messages, 0 props, 0 macros, 0 stage timers, 0 slide labels and "
                                "1 song usage entry."));
        QCOMPARE(titles(m_songs->songs()), QStringList{"Imported Hymn"});
    }

    void aFolderThatIsntAnExportFailsWithAReport()
    {
        QSignalSpy reloads(m_songs, &SongLibrary::itemsImported);
        QVERIFY(m_importer->importFrom(QUrl::fromLocalFile(m_dir.filePath("exports"))));
        QTRY_VERIFY(!m_importer->running());
        QCOMPARE(reloads.count(), 0);   // nothing was written

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Failed);
        QVERIFY(m_importer->needsLook());
        QVERIFY2(m_importer->report().startsWith(QStringLiteral("The import failed: ")), qPrintable(m_importer->report()));
    }

    void cancelWhileReadingAddsNothing()
    {
        m_importer->setBeforeRead(waitUntilStopped);
        QVERIFY(m_importer->importFrom(m_export));
        m_importer->cancel();
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Cancelled);
        QVERIFY(!m_importer->needsLook());   // the operator's own choice
        QVERIFY(m_songs->songs().isEmpty());
        QCOMPARE(m_importer->report().left(26), QStringLiteral("The import was cancelled. "));
    }

    void openingAnotherLibraryEndsTheImportWithoutWritingToIt()
    {
        m_importer->setBeforeRead(waitUntilStopped);
        QVERIFY(m_importer->importFrom(m_export));

        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Cancelled);
        QVERIFY(m_importer->needsLook());
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY2(m_importer->report().startsWith(kStoppedByLibraryChange), qPrintable(m_importer->report()));
    }

    void openingAnotherLibraryWhileWritingEndsTheImportWithoutWritingToIt()
    {
        // As soon as the writes start, before the first one.
        connect(m_importer.get(), &LibraryImporter::writingChanged, this, [this] {
            if (m_importer->writing())
                QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))));
        });
        QSignalSpy reloads(m_songs, &SongLibrary::itemsImported);
        QVERIFY(m_importer->importFrom(m_export));
        QTRY_VERIFY(!m_importer->running());

        QCOMPARE(m_importer->status(), LibraryImporter::Status::Cancelled);
        QVERIFY(!m_importer->writing());
        QVERIFY(m_songs->songs().isEmpty());
        QCOMPARE(reloads.count(), 0);
        QVERIFY2(m_importer->report().startsWith(kStoppedByLibraryChange), qPrintable(m_importer->report()));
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
    QUrl m_export;       // one song and one use of it
    QUrl m_fullExport;   // a service, a template, a presentation and a media file
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    std::unique_ptr<LibraryImporter> m_importer;
};

QTEST_MAIN(LibraryImporterTest)
#include "tst_libraryimporter.moc"

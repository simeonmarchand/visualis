#include "deck/deckimport.h"
#include "deck/deckreport.h"
#include "deck/slideimages.h"
#include "media/mediafiles.h"

#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

const QSize kOutput(320, 180);

void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), qPrintable(path));
}

// A slide image as PowerPoint's File > Export > PNG writes it.
void writeImage(const QString &path, QColor color, QSize size = {640, 360})
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(color);
    QVERIFY2(image.save(path), qPrintable(path));
}

bool near(QRgb actual, QColor expected)
{
    return std::abs(qRed(actual) - expected.red()) < 16 && std::abs(qGreen(actual) - expected.green()) < 16
        && std::abs(qBlue(actual) - expected.blue()) < 16;
}

} // namespace

// Tests turning a folder of slide images exported by PowerPoint, Keynote or Google Slides into
// a presentation's slides (#515). Covers listing and ordering the images, and convertDeck and
// DeckImport drawing them into the media folder as they do for a deck.
class SlideImagesTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_folder;
    QString m_media;

    DeckRequest request() const
    {
        return {.deck = m_folder, .kind = DeckKind::SlideImages, .mediaFolder = m_media, .outputSize = kOutput};
    }

    QStringList partials() const
    {
        return QDir(m_media + "/.partial").entryList(QDir::Files);
    }

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        QDir(m_dir.path()).removeRecursively();
        m_folder = m_dir.filePath("Sermon slides");
        QVERIFY(QDir().mkpath(m_folder));
        m_media = m_dir.filePath("media");
    }

    // --- listSlideImages ---

    // PowerPoint exports Slide1.png through Slide12.png, so the numbers must sort as numbers.
    void aFoldersSlideImagesAreInNaturalNameOrder()
    {
        for (const char *name : {"Slide10.png", "Slide2.PNG", "slide1.jpg", "Slide1.jpeg", "Slide02b.png", "Intro.png"})
            writeFile(m_folder + "/" + name, "image");
        QStringList names;
        for (const QString &path : listSlideImages(m_folder).images) {
            QCOMPARE(QFileInfo(path).absolutePath(), QFileInfo(m_folder).absoluteFilePath());
            names << QFileInfo(path).fileName();
        }
        QCOMPARE(names, (QStringList{"Intro.png", "Slide1.jpeg", "slide1.jpg", "Slide2.PNG", "Slide02b.png", "Slide10.png"}));
    }

    // A number too long for any integer type still compares by value. Names that differ only in
    // leading zeros or case still sort in a consistent order.
    void longNumbersAndTiesStillHaveAnOrder()
    {
        QVERIFY(naturalLess("Slide9999999999999999999999999.png", "Slide10000000000000000000000000.png"));
        QVERIFY(!naturalLess("Slide10000000000000000000000000.png", "Slide9999999999999999999999999.png"));
        QVERIFY(naturalLess("a01", "a1") != naturalLess("a1", "a01"));
        QVERIFY(naturalLess("Slide1", "slide1") != naturalLess("slide1", "Slide1"));
        QVERIFY(!naturalLess("Slide1", "Slide1"));
    }

    // Files that aren't PNG or JPEG are listed as skipped, so the report can name them. Hidden
    // files, such as Finder's .DS_Store, and subfolders aren't.
    void aFoldersOtherFilesAreSkipped()
    {
        for (const char *name : {"Slide1.png", "notes.txt", "Slide2.gif", ".DS_Store", "Slide3.png.zip"})
            writeFile(m_folder + "/" + name, "file");
        QVERIFY(QDir(m_folder).mkdir("Slide4.png"));
        const SlideImageFolder folder = listSlideImages(m_folder);
        QCOMPARE(folder.images.size(), 1);
        QCOMPARE(folder.skipped, (QStringList{"notes.txt", "Slide2.gif", "Slide3.png.zip"}));
    }

    // --- convertDeck ---

    // Each image becomes a slide in natural name order, fitted to the output on black the same
    // way as a PDF page. The test passes no soffice, so LibreOffice can't have run. The result
    // names the skipped files, and the slides have no speaker notes.
    void aFolderOfImagesBecomesOneSlidePerImage()
    {
        writeImage(m_folder + "/Slide10.png", Qt::blue);
        writeImage(m_folder + "/Slide2.jpg", Qt::green);
        writeImage(m_folder + "/Slide1.png", Qt::red, {400, 300});   // 4:3
        writeFile(m_folder + "/notes.txt", "not a slide");
        QList<std::pair<int, int>> progress;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel, [&](int done, int total) { progress << std::pair{done, total}; });
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.skipped, QStringList{"notes.txt"});
        QCOMPARE(progress, (QList<std::pair<int, int>>{{0, 3}, {1, 3}, {2, 3}, {3, 3}}));
        QCOMPARE(result.slides.size(), 3);
        const QList<QColor> colors{Qt::red, Qt::green, Qt::blue};
        for (int i = 0; i < 3; ++i) {
            const DeckSlide &slide = result.slides[i];
            QVERIFY2(slide.partial.startsWith(m_media + "/.partial/") && slide.partial.endsWith(".png"), qPrintable(slide.partial));
            QCOMPARE(slide.size, kOutput);
            QCOMPARE(slide.notes, QString());
            const QImage image(slide.partial);
            QCOMPARE(image.size(), kOutput);
            QVERIFY2(near(image.pixel(160, 90), colors[i]), qPrintable(QString::number(i)));
        }
        // The 4:3 slide gets black bars at the sides.
        QVERIFY(near(QImage(result.slides[0].partial).pixel(5, 90), Qt::black));
        QVERIFY(!result.source.isNull());
    }

    // An image tagged with another colour space is converted to sRGB, so it shows as it did in
    // the program that exported it. Mid-grey in linear light is about 188 in sRGB.
    void anImageInAnotherColourSpaceIsConvertedToSrgb()
    {
        QImage image(64, 36, QImage::Format_RGB32);
        image.fill(QColor(128, 128, 128));
        image.setColorSpace(QColorSpace(QColorSpace::Primaries::SRgb, QColorSpace::TransferFunction::Linear));
        QVERIFY(image.save(m_folder + "/Slide1.png"));
        QVERIFY(QImage(m_folder + "/Slide1.png").colorSpace().isValid());
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const QRgb shown = QImage(result.slides[0].partial).pixel(160, 90);
        QVERIFY2(std::abs(qGreen(shown) - 188) <= 3, qPrintable(QString::number(qGreen(shown))));
    }

    // An image over Qt's default 256 MB decode limit still imports, because slides use the media
    // import's limit (medialimits.h).
    void anImageAsLargeAsMediaTakesBecomesASlide()
    {
        writeImage(m_folder + "/Slide1.png", Qt::red, {8200, 8200});   // about 270 MB decoded
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(near(QImage(result.slides[0].partial).pixel(160, 90), Qt::red));
    }

    // The importer refuses a folder with no PNG or JPEG images, and the message says it has none.
    void aFolderWithNoImagesIsRefused()
    {
        writeFile(m_folder + "/Sermon.gif", "GIF89a");
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::NotADeck);
        QCOMPARE(result.error, QStringLiteral("\"Sermon slides\" has no PNG or JPEG slide images."));
        QVERIFY(partials().isEmpty());
    }

    // An unreadable image stops the import, so no slide goes missing from the sermon. The import
    // removes the slides it already wrote.
    void aSlideImageThatCantBeReadIsReported()
    {
        writeImage(m_folder + "/Slide1.png", Qt::red);
        writeFile(m_folder + "/Slide2.png", "not a PNG");
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::Unreadable);
        QVERIFY2(result.error.startsWith("\"Slide2.png\" couldn't be read: ") && result.error.endsWith('.'),
                 qPrintable(result.error));
        QVERIFY(partials().isEmpty());
    }

    void cancellingAFolderImportRemovesTheSlidesWritten()
    {
        for (int i = 1; i <= 3; ++i)
            writeImage(m_folder + QStringLiteral("/Slide%1.png").arg(i), Qt::red);
        std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel, [&](int done, int) {
            if (done == 1)
                cancel = true;
        });
        QCOMPARE(result.failure, DeckFailure::Cancelled);
        QVERIFY(result.slides.isEmpty());
        QVERIFY(partials().isEmpty());
    }

    void aFolderWithTooManyImagesIsRefusedBeforeAnyIsDrawn()
    {
        for (int i = 1; i <= kMaxDeckSlides + 1; ++i)
            writeFile(m_folder + QStringLiteral("/Slide%1.png").arg(i), "x");
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::TooManyPages);
        QVERIFY2(result.error.contains(QString::number(kMaxDeckSlides + 1)), qPrintable(result.error));
        QVERIFY(partials().isEmpty());
    }

    // A source that changed kind since its import isn't read as its old kind. A re-import of a
    // folder that became a file reports the source as not found.
    void aSourceOfAnotherKindIsNotFound()
    {
        QVERIFY(QDir(m_folder).removeRecursively());
        writeFile(m_folder, "a file now");
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::Unreadable);
        QCOMPARE(result.error, QStringLiteral("\"Sermon slides\" couldn't be found."));
    }

    // --- DeckImport ---

    // A folder of slide images needs no converter. The import keeps the skipped files for the
    // report.
    void aFolderOfImagesImportsWithNoConverterInstalled()
    {
        writeImage(m_folder + "/Slide1.png", Qt::red);
        writeImage(m_folder + "/Slide2.png", Qt::blue);
        writeFile(m_folder + "/Slide3.gif", "GIF89a");
        DeckImport import;
        QList<DeckImport::Status> statuses;
        connect(&import, &DeckImport::statusChanged, this, [&] { statuses << import.status(); });
        import.start(m_folder, DeckKind::SlideImages, {}, m_media, kOutput);
        QTRY_VERIFY_WITH_TIMEOUT(import.status() != DeckImport::Rendering, 60000);
        QCOMPARE(statuses, (QList<DeckImport::Status>{DeckImport::Rendering, DeckImport::Finished}));
        QCOMPARE(import.slides().size(), 2);
        QCOMPARE(import.skipped(), QStringList{"Slide3.gif"});
        QVERIFY(!import.sourceStamp().isNull());
    }

    // --- imageFolderWarnings ---

    // The report lists the skipped files and says once that the slides have no speaker notes.
    void theWarningsListTheSkippedFilesAndSayThereAreNoNotes()
    {
        const QString noNotes = QStringLiteral("Slide images have no speaker notes, so the stage display shows none "
                                               "for these slides.");
        QCOMPARE(imageFolderWarnings({"notes.txt", "Slide3.gif"}),
                 QStringLiteral("These files in the folder aren't PNG or JPEG images, so they were left out:\n"
                                "    notes.txt\n"
                                "    Slide3.gif\n\n")
                     + noNotes);
        QCOMPARE(imageFolderWarnings({}), noNotes);
    }
};

QTEST_MAIN(SlideImagesTest)
#include "tst_slideimages.moc"

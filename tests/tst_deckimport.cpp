#include "deck/deckimport.h"
#include "deck/deckreport.h"
#include "deck/installedfonts.h"
#include "deck/pdfpages.h"
#include "deck/process.h"
#include "fakesoffice.h"
#include "media/mediafiles.h"
#include "syntheticdeck.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtTest>

#include <chrono>
#include <thread>

#ifdef Q_OS_UNIX
#include <stdlib.h>   // getloadavg
#endif
#ifdef Q_OS_MACOS
#include <CoreGraphics/CoreGraphics.h>
#endif

using namespace visualis;
using fakesoffice::self;

namespace {

const QSize kOutput(320, 180);

// A synthetic deck's PDF: a 16:9 page red on top and blue below, a 4:3 page all green, then
// `blank` white 16:9 pages.
void writeFixturePdf(const QString &path, int blank = 1)
{
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageMargins({});
    pdf.setPageSize(QPageSize(QSizeF(960, 540), QPageSize::Point));
    QPainter painter(&pdf);
    painter.fillRect(QRect(0, 0, 960, 270), Qt::red);
    painter.fillRect(QRect(0, 270, 960, 270), Qt::blue);
    pdf.setPageSize(QPageSize(QSizeF(720, 540), QPageSize::Point));
    pdf.newPage();
    painter.fillRect(QRect(0, 0, 720, 540), Qt::green);
    pdf.setPageSize(QPageSize(QSizeF(960, 540), QPageSize::Point));
    for (int i = 0; i < blank; ++i) {
        pdf.newPage();
        painter.fillRect(QRect(0, 0, 960, 540), Qt::white);
    }
}

// A 4:3 page with only a small black square in its middle and no background of its own, as in
// many PDFs printed from a word processor.
void writePdfWithNoBackground(const QString &path)
{
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageMargins({});
    pdf.setPageSize(QPageSize(QSizeF(720, 540), QPageSize::Point));
    QPainter painter(&pdf);
    painter.fillRect(QRect(340, 250, 40, 40), Qt::black);
}

// A 200 by 100 point page, red on the left and blue on the right, whose /Rotate of 90 turns it a
// quarter turn clockwise. Upright, it's red on top and blue below. QPdfWriter can't write /Rotate.
void writeRotatedPdf(const QString &path)
{
    const QByteArray content = "1 0 0 rg 0 0 100 100 re f 0 0 1 rg 100 0 100 100 re f";
    const QList<QByteArray> objects{
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Rotate 90 /Contents 4 0 R >>",
        "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream",
    };
    QByteArray pdf = "%PDF-1.4\n";
    QList<qsizetype> offsets;
    for (qsizetype i = 0; i < objects.size(); ++i) {
        offsets << pdf.size();
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const qsizetype xref = pdf.size();
    pdf += "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (const qsizetype offset : std::as_const(offsets))
        pdf += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    pdf += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n"
         + QByteArray::number(xref) + "\n%%EOF\n";
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(pdf) != pdf.size())
        qFatal("couldn't write the rotated PDF");
}

#ifdef Q_OS_MACOS
// A one-page PDF that opens only with a user password.
void writePasswordProtectedPdf(const QString &path)
{
    const QByteArray file = QFile::encodeName(path);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8 *>(file.constData()),
                                                           file.size(), false);
    CFMutableDictionaryRef info = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                            &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(info, kCGPDFContextUserPassword, CFSTR("user"));
    CFDictionarySetValue(info, kCGPDFContextOwnerPassword, CFSTR("owner"));
    const CGRect box = CGRectMake(0, 0, 960, 540);
    CGContextRef context = CGPDFContextCreateWithURL(url, &box, info);
    if (!context)
        qFatal("couldn't write the password-protected PDF");
    CGPDFContextBeginPage(context, nullptr);
    CGContextSetRGBFillColor(context, 1, 0, 0, 1);
    CGContextFillRect(context, box);
    CGPDFContextEndPage(context);
    CGPDFContextClose(context);
    CGContextRelease(context);
    CFRelease(info);
    CFRelease(url);
}
#endif

bool near(QRgb actual, QColor expected)
{
    return std::abs(qRed(actual) - expected.red()) < 16 && std::abs(qGreen(actual) - expected.green()) < 16
        && std::abs(qBlue(actual) - expected.blue()) < 16;
}

// A slide image as PowerPoint's File > Export > PNG writes it (#515).
void writeImage(const QString &path, QColor color, QSize size = {640, 360})
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(color);
    QVERIFY2(image.save(path), qPrintable(path));
}

QStringList partials(const QString &mediaFolder)
{
    return QDir(mediaFolder + "/.partial").entryList(QDir::Files);
}

// The higher of the 1- and 5-minute load averages, so a load that eased in the last minute of
// a long run still counts. 0 where there's none to read.
double loadAverage()
{
#ifdef Q_OS_UNIX
    double loads[2] = {};
    if (getloadavg(loads, 2) == 2)
        return qMax(loads[0], loads[1]);
#endif
    return 0;
}

} // namespace

// Tests turning a deck into stored slide images (#343): drawing PDF pages, the pipeline that
// turns a deck into PNGs in the media folder, and DeckImport, which runs it off the GUI thread.
class DeckImportTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_deck;
    QString m_pdf;
    QString m_media;

    DeckRequest request() const
    {
        return {m_deck, self(), m_media, kOutput, {}};
    }

    // Rows for a test that runs on a deck, which the fake soffice turns into m_pdf, and on
    // m_pdf given directly (#344). Both rows run the same page drawing code.
    static void addSourceRows()
    {
        QTest::addColumn<bool>("pdf");
        QTest::newRow("deck") << false;
        QTest::newRow("pdf") << true;
    }

    DeckRequest sourceRequest() const
    {
        QFETCH(bool, pdf);
        DeckRequest r = request();
        if (pdf)
            r.deck = m_pdf;
        return r;
    }

    static Converters libreOffice(const QString &soffice)
    {
        Converters c;
        c.libreOffice = {Converter::Kind::LibreOffice, soffice, "7.6"};
        return c;
    }

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        QDir(m_dir.path()).removeRecursively();
        QDir().mkpath(m_dir.path());
        m_deck = m_dir.filePath("Sermon.pptx");
        QFile deck(m_deck);
        QVERIFY(deck.open(QIODevice::WriteOnly));
        deck.write("PK synthetic deck");
        deck.close();
        m_pdf = m_dir.filePath("fixture.pdf");
        writeFixturePdf(m_pdf);
        m_media = m_dir.filePath("media");
        qputenv(fakesoffice::kMode, "convert");
        qputenv(fakesoffice::kPdf, QFile::encodeName(m_pdf));
    }

    void cleanupTestCase()
    {
        qunsetenv(fakesoffice::kMode);
    }

    // --- fontFacesIn ---

    // The faces come from the font files themselves, so a font LibreOffice can't see isn't
    // counted as installed (#484).
    void theFacesInAFontFolderAreRead()
    {
#ifndef Q_OS_MACOS
        QSKIP("the folders are read on macOS only");
#else
        const QString folder = m_dir.filePath("fonts/nested");
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(QFile::copy("/System/Library/Fonts/Helvetica.ttc", folder + "/Helvetica.ttc"));
        QFile notAFont(m_dir.filePath("fonts/readme.txt"));
        QVERIFY(notAFont.open(QIODevice::WriteOnly));
        notAFont.write("not a font");
        notAFont.close();

        const QList<FontFace> faces = fontFacesIn({m_dir.filePath("fonts"), m_dir.filePath("no-such-folder")});
        QVERIFY2(faces.contains(FontFace{"Helvetica", "Regular", 400, false}), qPrintable(QString::number(faces.size())));
        QVERIFY(faces.contains(FontFace{"Helvetica", "Bold", 700, false}));
        QVERIFY(faces.contains(FontFace{"Helvetica", "Oblique", 400, true}));
        QVERIFY(faces.contains(FontFace{"Helvetica", "Light", 300, false}));
        for (const FontFace &face : faces)
            QCOMPARE(face.family, QString("Helvetica"));
#endif
    }

    // Cancelling an import doesn't wait for the scan of every font on the Mac.
    void aCancelledScanStopsEarly()
    {
#ifndef Q_OS_MACOS
        QSKIP("the folders are read on macOS only");
#else
        const std::atomic_bool cancel = true;
        QVERIFY(fontFacesIn({"/System/Library/Fonts"}, &cancel).isEmpty());
        QVERIFY(!fontFacesIn({"/System/Library/Fonts"}).isEmpty());
#endif
    }

    // --- PdfPages ---

    void pdfPagesAreCountedAndDrawnTheRightWayUp()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        const PdfPages pages(m_pdf);
        QVERIFY2(pages.error().isEmpty(), qPrintable(pages.error()));
        QCOMPARE(pages.count(), 3);
        const QImage first = pages.render(0, kOutput);
        QCOMPARE(first.size(), kOutput);
        QVERIFY(!first.hasAlphaChannel() || first.pixelColor(0, 0).alpha() == 255);
        QVERIFY(near(first.pixel(160, 45), Qt::red));
        QVERIFY(near(first.pixel(160, 135), Qt::blue));
    }

    // A 4:3 slide on a 16:9 output keeps its shape, with black bars at the sides.
    void aPageOfAnotherShapeIsLetterboxedOnBlack()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        const QImage image = PdfPages(m_pdf).render(1, kOutput);
        QVERIFY(near(image.pixel(160, 90), Qt::green));
        QVERIFY(near(image.pixel(10, 90), Qt::black));
        QVERIFY(near(image.pixel(310, 90), Qt::black));
        QVERIFY(near(image.pixel(160, 2), Qt::green));   // full height: no bars above or below
    }

    // CoreGraphics draws only the page's content, so the import fills the page white first, as
    // PDF viewers do. The bars outside the page stay black.
    void aPageWithNoBackgroundIsDrawnOnWhite()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        writePdfWithNoBackground(m_pdf);
        const QImage image = PdfPages(m_pdf).render(0, kOutput);
        QVERIFY(near(image.pixel(60, 20), Qt::white));
        QVERIFY(near(image.pixel(160, 90), Qt::black));   // the square
        QVERIFY(near(image.pixel(10, 90), Qt::black));    // a bar
    }

    // The import applies a page's /Rotate, so a portrait page stored sideways is drawn upright.
    void aRotatedPageIsDrawnUpright()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        writeRotatedPdf(m_pdf);
        const PdfPages pages(m_pdf);
        QVERIFY2(pages.error().isEmpty(), qPrintable(pages.error()));
        // Upright, the page is 100 by 200 points, which fills 90 by 180 pixels in the middle of
        // the output.
        const QImage image = pages.render(0, kOutput);
        QVERIFY(near(image.pixel(160, 45), Qt::red));
        QVERIFY(near(image.pixel(160, 135), Qt::blue));
        QVERIFY(near(image.pixel(20, 90), Qt::black));
        QVERIFY(near(image.pixel(300, 90), Qt::black));
    }

    void aPageOutOfRangeIsANullImage()
    {
        const PdfPages pages(m_pdf);
        QVERIFY(pages.render(-1, kOutput).isNull());
        QVERIFY(pages.render(3, kOutput).isNull());
    }

    void aFileThatIsntAPdfIsReported()
    {
        const PdfPages pages(m_deck);
        QVERIFY(!pages.error().isEmpty());
        QCOMPARE(pages.count(), 0);
    }

    // --- convertDeck ---

    void aDeckBecomesOnePngPerSlideInTheMediaFolder()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QList<std::pair<int, int>> progress;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel, [&](int done, int total) { progress << std::pair{done, total}; });
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides.size(), 3);
        QCOMPARE(progress, (QList<std::pair<int, int>>{{0, 3}, {1, 3}, {2, 3}, {3, 3}}));
        for (const DeckSlide &slide : result.slides) {
            QVERIFY2(slide.partial.startsWith(m_media + "/.partial/") && slide.partial.endsWith(".png"), qPrintable(slide.partial));
            QFile file(slide.partial);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray bytes = file.readAll();
            QCOMPARE(slide.contentHash, QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
            QImage image;
            QVERIFY(image.loadFromData(bytes, "PNG"));
            QCOMPARE(image.size(), kOutput);
            QCOMPARE(slide.size, kOutput);
        }
        QVERIFY(near(QImage(result.slides[0].partial).pixel(160, 45), Qt::red));
    }

    void aFailedConversionWritesNothing()
    {
        qputenv(fakesoffice::kMode, "fail");
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::ConverterFailed);
        QVERIFY(result.slides.isEmpty());
        QVERIFY(partials(m_media).isEmpty());
    }

    void aPdfThatCantBeReadIsReported()
    {
        qputenv(fakesoffice::kPdf, QFile::encodeName(m_deck));   // not a PDF
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::RenderFailed);
        QVERIFY(!result.error.isEmpty());
    }

    void aDeckWithTooManySlidesIsRefusedBeforeAnyIsDrawn_data() { addSourceRows(); }
    void aDeckWithTooManySlidesIsRefusedBeforeAnyIsDrawn()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are counted on macOS only (pdfpages.h)");
#endif
        writeFixturePdf(m_pdf, kMaxDeckSlides - 1);   // two more pages make kMaxDeckSlides + 1
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(sourceRequest(), cancel);
        QCOMPARE(result.failure, DeckFailure::TooManyPages);
        QVERIFY2(result.error.contains(QString::number(kMaxDeckSlides + 1)), qPrintable(result.error));
        QVERIFY(partials(m_media).isEmpty());
    }

    void cancellingWhileDrawingRemovesTheSlidesWritten_data() { addSourceRows(); }
    void cancellingWhileDrawingRemovesTheSlidesWritten()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(sourceRequest(), cancel, [&](int done, int) {
            if (done == 1)
                cancel = true;
        });
        QCOMPARE(result.failure, DeckFailure::Cancelled);
        QVERIFY(result.slides.isEmpty());
        QVERIFY(partials(m_media).isEmpty());
    }

    // A media folder that can't be written to fails before LibreOffice runs, not after.
    void anUnwritableMediaFolderFailsBeforeConverting()
    {
        qputenv(fakesoffice::kMode, "hang");
        QFile file(m_media);   // a file where the folder should be
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QElapsedTimer t;
        t.start();
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::StoreFailed);
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }

    // A slide that can't be written fails the import, and the import removes the slides before it.
    void aSlideThatCantBeWrittenRemovesTheSlidesBefore()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        // After the first slide, .partial/ becomes a link to where it was moved. partialFolder
        // rejects a link, so writing fails, but removing the first slide's file still works.
        const QString moved = m_dir.filePath("moved-partial");
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel, [&](int done, int) {
            if (done == 1) {
                QVERIFY(QDir().rename(m_media + "/.partial", moved));
                QVERIFY(QFile::link(moved, m_media + "/.partial"));
            }
        });
        QCOMPARE(result.failure, DeckFailure::StoreFailed);
        QVERIFY2(result.error.contains("Slide 2"), qPrintable(result.error));
        QVERIFY(result.slides.isEmpty());
        QCOMPARE(QDir(moved).entryList(QDir::Files), QStringList());
    }

    // #484: the import's result carries the missing-fonts list for the error UI (#348).
    void aConvertedDeckListsItsFontsThatArentInstalled()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::oneSlide({"Helvetica", "No Such Font"})));
        DeckRequest r = request();
        r.pdf.installedFonts = {{"Helvetica", "Regular", 400, false}};
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.fonts.missing, QStringList{"No Such Font"});
        QVERIFY2(result.fonts.error.isEmpty(), qPrintable(result.fonts.error));
    }

    // Each slide has its speaker notes for the stage display (#346). The fixture PDF has 3 pages.
    void aConvertedDecksSlidesCarryTheirNotes()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        using syntheticdeck::notesPage;
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{notesPage({"One"})}, {}, {notesPage({"Three"})}})));
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides.size(), 3);
        QCOMPARE(result.slides[0].notes, QStringLiteral("One"));
        QCOMPARE(result.slides[1].notes, QString());
        QCOMPARE(result.slides[2].notes, QStringLiteral("Three"));
        QCOMPARE(result.notesProblem, QString());
    }

    // Notes that don't match the slides one for one can't be placed. Wrong notes on the stage display
    // are worse than none, so the slides import without notes and the import tells the operator why.
    void notesThatDontMatchTheSlidesAreLeftOut()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        using syntheticdeck::notesPage;
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{notesPage({"One"})}, {notesPage({"Two"})}})));
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides.size(), 3);
        for (const DeckSlide &slide : result.slides)
            QCOMPARE(slide.notes, QString());
        QVERIFY2(result.notesProblem.contains("2 slides") && result.notesProblem.contains("3"), qPrintable(result.notesProblem));
    }

    // Notes over the slide-notes limit are cut, and the import names those slides, so the
    // operator knows before the service that the stage shows only the start of them.
    void slidesWhoseNotesWereCutAreNamed()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        using syntheticdeck::notesPage;
        const QString manuscript(3000, QLatin1Char('m'));
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{notesPage({"One"})}, {notesPage({manuscript})},
                                                                            {notesPage({manuscript})}})));
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides[0].notes, QStringLiteral("One"));
        QCOMPARE(result.slides[1].notes.size(), 2000);
        QCOMPARE(result.notesProblem, QStringLiteral("PowerPoint slides 2 and 3 have notes over 2000 characters. The "
                                                     "stage display shows the first 2000 of each."));
    }

    // A deck whose notes can't be read still imports, and says why it has no notes.
    void aDeckWhoseNotesCantBeReadStillImports()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);   // init's deck isn't a real zip
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides.size(), 3);
        QVERIFY(result.slides[0].notes.isEmpty());
        QVERIFY(result.notesProblem.startsWith("Couldn't read the deck's notes: "));
    }

    // --- a PDF, with no converter (#344) ---

    // A deck or PDF that's gone, such as one moved before a re-import (#347), is reported as not
    // found, before LibreOffice or the PDF drawing runs.
    void aMissingDeckIsReportedAsNotFound_data() { addSourceRows(); }
    void aMissingDeckIsReportedAsNotFound()
    {
        const DeckRequest r = sourceRequest();
        QVERIFY(QFile::remove(r.deck));
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QCOMPARE(result.failure, DeckFailure::Unreadable);
        QCOMPARE(result.error, QStringLiteral("\"%1\" couldn't be found.").arg(QFileInfo(r.deck).fileName()));
    }

    // The import stamps the deck before reading it (#347). A save while the slides are drawn then
    // shows as a change afterwards instead of going unnoticed.
    void theDeckIsStampedBeforeItsConverted_data() { addSourceRows(); }
    void theDeckIsStampedBeforeItsConverted()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        const DeckRequest r = sourceRequest();
        const DeckStamp before = stampOf(r.deck);
        QVERIFY(!before.isNull());
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel, [&](int done, int) {
            if (done != 0)
                return;
            QFile deck(r.deck);
            QVERIFY(deck.open(QIODevice::Append));
            deck.write("saved again");
        });
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.source, before);
        QVERIFY(stampOf(r.deck) != before);
    }

    // A folder of slide images becomes one slide per image in natural name order, each fitted
    // to the output on black as a PDF page is (#515). It needs no LibreOffice: the fake soffice
    // fails. Other files are skipped and named, and the slides have no notes.
    void aFolderOfImagesBecomesOneSlidePerImage()
    {
        qputenv(fakesoffice::kMode, "fail");
        const QString folder = m_dir.filePath("Sermon slides");
        QVERIFY(QDir().mkpath(folder));
        writeImage(folder + "/Slide10.png", Qt::blue);
        writeImage(folder + "/Slide2.jpg", Qt::green);
        writeImage(folder + "/Slide1.png", Qt::red, {400, 300});   // 4:3
        QFile notes(folder + "/notes.txt");
        QVERIFY(notes.open(QIODevice::WriteOnly) && notes.write("not a slide") > 0);
        notes.close();
        DeckRequest r = request();
        r.deck = folder;
        QList<std::pair<int, int>> progress;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel, [&](int done, int total) { progress << std::pair{done, total}; });
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(result.imageFolder);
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
        // The 4:3 slide gets bars at the sides.
        QVERIFY(near(QImage(result.slides[0].partial).pixel(5, 90), Qt::black));
        QVERIFY(!result.source.isNull());
    }

    // A folder with no PNG or JPEG images is refused with a message that says so.
    void aFolderWithNoImagesIsRefused()
    {
        const QString folder = m_dir.filePath("Empty");
        QVERIFY(QDir().mkpath(folder));
        QFile other(folder + "/Sermon.gif");
        QVERIFY(other.open(QIODevice::WriteOnly) && other.write("GIF89a") > 0);
        other.close();
        DeckRequest r = request();
        r.deck = folder;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QCOMPARE(result.failure, DeckFailure::NotADeck);
        QCOMPARE(result.error, QStringLiteral("\"Empty\" has no PNG or JPEG slide images."));
        QVERIFY(partials(m_media).isEmpty());
    }

    // An image that can't be read stops the import rather than leave a slide out of the sermon.
    // The slides already written are removed.
    void aSlideImageThatCantBeReadIsReported()
    {
        const QString folder = m_dir.filePath("Slides");
        QVERIFY(QDir().mkpath(folder));
        writeImage(folder + "/Slide1.png", Qt::red);
        QFile broken(folder + "/Slide2.png");
        QVERIFY(broken.open(QIODevice::WriteOnly) && broken.write("not a PNG") > 0);
        broken.close();
        DeckRequest r = request();
        r.deck = folder;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QCOMPARE(result.failure, DeckFailure::Unreadable);
        QVERIFY2(result.error.startsWith("\"Slide2.png\" couldn't be read"), qPrintable(result.error));
        QVERIFY(partials(m_media).isEmpty());
    }

    void cancellingAFolderImportRemovesTheSlidesWritten()
    {
        const QString folder = m_dir.filePath("Slides");
        QVERIFY(QDir().mkpath(folder));
        for (int i = 1; i <= 3; ++i)
            writeImage(folder + QStringLiteral("/Slide%1.png").arg(i), Qt::red);
        DeckRequest r = request();
        r.deck = folder;
        std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel, [&](int done, int) {
            if (done == 1)
                cancel = true;
        });
        QCOMPARE(result.failure, DeckFailure::Cancelled);
        QVERIFY(result.slides.isEmpty());
        QVERIFY(partials(m_media).isEmpty());
    }

    void aFolderWithTooManyImagesIsRefusedBeforeAnyIsDrawn()
    {
        const QString folder = m_dir.filePath("Slides");
        QVERIFY(QDir().mkpath(folder));
        for (int i = 1; i <= kMaxDeckSlides + 1; ++i) {
            QFile f(folder + QStringLiteral("/Slide%1.png").arg(i));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write("x") > 0);
        }
        DeckRequest r = request();
        r.deck = folder;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QCOMPARE(result.failure, DeckFailure::TooManyPages);
        QVERIFY2(result.error.contains(QString::number(kMaxDeckSlides + 1)), qPrintable(result.error));
        QVERIFY(partials(m_media).isEmpty());
    }

    // A PDF exported from PowerPoint, Keynote or Google Slides needs no LibreOffice. The fake
    // soffice fails, so any successful result means LibreOffice never ran.
    void aPdfBecomesSlidesWithoutLibreOffice()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        qputenv(fakesoffice::kMode, "fail");
        DeckRequest r = request();
        r.deck = m_pdf;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides.size(), 3);
        QVERIFY(near(QImage(result.slides[0].partial).pixel(160, 45), Qt::red));
        QCOMPARE(result.fonts.missing, QStringList());
        // A PDF has no notes, and that isn't an error.
        QCOMPARE(result.slides[0].notes, QString());
        QCOMPARE(result.notesProblem, QString());
    }

    // The import reports a PDF that's damaged or locked, and writes nothing. A missing one is
    // aMissingDeckIsReportedAsNotFound.
    void aDamagedPdfFileIsReported_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("error");
        QTest::newRow("truncated") << "truncated" << "";
#ifdef Q_OS_MACOS
        QTest::newRow("password-protected") << "password" << "password";
#endif
    }

    void aDamagedPdfFileIsReported()
    {
        QFETCH(QString, kind);
        QFETCH(QString, error);
        DeckRequest r = request();
        r.deck = m_dir.filePath("Broken.pdf");
        if (kind == "truncated") {
            QFile f(r.deck);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("%PDF-1.4 truncated");
        }
#ifdef Q_OS_MACOS
        if (kind == "password")
            writePasswordProtectedPdf(r.deck);
#endif
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QCOMPARE(result.failure, DeckFailure::RenderFailed);
        QVERIFY2(!result.error.isEmpty() && result.error.contains(error), qPrintable(result.error));
        QVERIFY(partials(m_media).isEmpty());
    }

    // --- DeckImport ---

    // Whoever keeps the slides publishes them and saves their rows in one step (#345), as media
    // imports do (mediafiles.h). So the import stops at partial copies.
    void anImportLeavesItsSlidesAsPartialCopies()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        DeckImport import;
        QList<DeckImport::Status> statuses;
        connect(&import, &DeckImport::statusChanged, this, [&] { statuses << import.status(); });
        QSignalSpy progress(&import, &DeckImport::progressChanged);
        import.start(m_deck, libreOffice(self()), m_media, kOutput);
        QTRY_VERIFY_WITH_TIMEOUT(import.status() != DeckImport::Converting && import.status() != DeckImport::Rendering, 60000);
        QCOMPARE(import.status(), DeckImport::Finished);
        QCOMPARE(statuses, (QList<DeckImport::Status>{DeckImport::Converting, DeckImport::Rendering, DeckImport::Finished}));
        QCOMPARE(import.slideCount(), 3);
        QCOMPARE(import.slidesDone(), 3);
        QVERIFY(progress.size() >= 4);

        const QList<DeckSlide> slides = import.slides();
        QCOMPARE(slides.size(), 3);
        QStringList written;
        for (const DeckSlide &slide : slides) {
            QVERIFY(QFileInfo(slide.partial).isFile());
            QCOMPARE(slide.size, kOutput);
            written << QFileInfo(slide.partial).fileName();
        }
        written.sort();
        QCOMPARE(partials(m_media), written);
        QCOMPARE(QDir(m_media).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{".partial"});
    }

    // The import checks against the fonts on this Mac. Every Mac has Helvetica.
    void anImportExposesTheMissingFonts()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::oneSlide({"Helvetica Bold", "No Such Font"})));
        DeckImport import;
        import.start(m_deck, libreOffice(self()), m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QCOMPARE(import.missingFonts(), QStringList{"No Such Font"});
        QCOMPARE(import.property("missingFonts").toStringList(), QStringList{"No Such Font"});
        QCOMPARE(import.fontCheckError(), QString());

        // The next import starts with an empty list. A deck whose fonts can't be read reports that.
        QFile junk(m_deck);
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("PK synthetic deck");
        junk.close();
        import.start(m_deck, libreOffice(self()), m_media, kOutput);
        QVERIFY(import.missingFonts().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QVERIFY(import.missingFonts().isEmpty());
        QVERIFY(!import.property("fontCheckError").toString().isEmpty());
    }

    // The slides keep their notes, and the import says why a deck has none (#346), for #348's UI.
    void anImportKeepsTheNotesAndSaysWhyThereAreNone()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        using syntheticdeck::notesPage;
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{notesPage({"One"})}, {}, {}})));
        DeckImport import;
        import.start(m_deck, libreOffice(self()), m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QCOMPARE(import.slides().value(0).notes, QStringLiteral("One"));
        QCOMPARE(import.notesProblem(), QString());

        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{notesPage({"One"})}})));
        import.start(m_deck, libreOffice(self()), m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QCOMPARE(import.slides().value(0).notes, QString());
        QVERIFY(!import.property("notesProblem").toString().isEmpty());
    }

    // The operator window and outputs never wait on LibreOffice.
    void startReturnsAtOnceAndCancelStopsAHungConverter()
    {
        qputenv(fakesoffice::kMode, "hang");
        DeckImport import;
        QElapsedTimer t;
        t.start();
        import.start(m_deck, libreOffice(self()), m_media, kOutput);
        QVERIFY2(t.elapsed() < 1000, QByteArray::number(t.elapsed()));
        QCOMPARE(import.status(), DeckImport::Converting);
        import.cancel();
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Cancelled, 10000);
        QCOMPARE(import.failure(), DeckFailure::Cancelled);
        QVERIFY(import.slides().isEmpty());
    }

    void aHungConverterFailsAfterTheTimeout()
    {
        qputenv(fakesoffice::kMode, "hang");
        DeckImport import;
        import.setTimeout(500);
        import.start(m_deck, libreOffice(self()), m_media, kOutput);
        // The font scan runs before LibreOffice, and took over 10 s once under a load average of 30.
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Failed, 60000);
        QCOMPARE(import.failure(), DeckFailure::TimedOut);
        QVERIFY(!import.error().isEmpty());
    }

    // Quitting mid-conversion mustn't wait for the converter to finish.
    void destroyingAnImportStopsItsConverter()
    {
        qputenv(fakesoffice::kMode, "hang");
        auto *import = new DeckImport;
        import->start(m_deck, libreOffice(self()), m_media, kOutput);
        QElapsedTimer t;
        t.start();
        delete import;
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }

    // A PDF needs no converter, so its import goes straight to drawing slides. No font check runs,
    // because a PDF embeds its own fonts.
    void aPdfImportsWithNoConverterInstalled()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        DeckImport import;
        QList<DeckImport::Status> statuses;
        connect(&import, &DeckImport::statusChanged, this, [&] { statuses << import.status(); });
        import.start(m_pdf, {}, m_media, kOutput);
        QTRY_VERIFY_WITH_TIMEOUT(import.status() != DeckImport::Rendering, 60000);
        QCOMPARE(import.status(), DeckImport::Finished);
        QCOMPARE(statuses, (QList<DeckImport::Status>{DeckImport::Rendering, DeckImport::Finished}));
        QCOMPARE(import.slides().size(), 3);
        QCOMPARE(import.slidesDone(), 3);
        QCOMPARE(import.missingFonts(), QStringList());
        QCOMPARE(import.fontCheckError(), QString());
    }

    // A folder of slide images needs no converter either (#515), and the import keeps the files
    // it skipped for the report.
    void aFolderOfImagesImportsWithNoConverterInstalled()
    {
        const QString folder = m_dir.filePath("Slides");
        QVERIFY(QDir().mkpath(folder));
        writeImage(folder + "/Slide1.png", Qt::red);
        writeImage(folder + "/Slide2.png", Qt::blue);
        QFile other(folder + "/Slide3.gif");
        QVERIFY(other.open(QIODevice::WriteOnly) && other.write("GIF89a") > 0);
        other.close();
        DeckImport import;
        QList<DeckImport::Status> statuses;
        connect(&import, &DeckImport::statusChanged, this, [&] { statuses << import.status(); });
        import.start(folder, {}, m_media, kOutput);
        QTRY_VERIFY_WITH_TIMEOUT(import.status() != DeckImport::Rendering, 60000);
        QCOMPARE(statuses, (QList<DeckImport::Status>{DeckImport::Rendering, DeckImport::Finished}));
        QCOMPARE(import.slides().size(), 2);
        QVERIFY(import.imageFolder());
        QCOMPARE(import.skipped(), QStringList{"Slide3.gif"});
        QVERIFY(!import.sourceStamp().isNull());
    }

    void withoutLibreOfficeTheImportFailsAndSaysWhatToInstall()
    {
        DeckImport import;
        import.start(m_deck, {}, m_media, kOutput);
        QCOMPARE(import.status(), DeckImport::Failed);
        QCOMPARE(import.failure(), DeckFailure::NoConverter);
        QVERIFY2(import.error().contains("LibreOffice"), qPrintable(import.error()));

        // Visualis doesn't drive PowerPoint for Mac yet (#485), so PowerPoint alone isn't enough.
        Converters powerPointOnly;
        powerPointOnly.powerPoint = {Converter::Kind::PowerPoint, "/Applications/Microsoft PowerPoint.app", "16.80"};
        import.start(m_deck, powerPointOnly, m_media, kOutput);
        QCOMPARE(import.failure(), DeckFailure::NoConverter);
        QVERIFY2(import.error().contains("Install LibreOffice"), qPrintable(import.error()));
    }

    // --- the deck report (#348) ---

    // A deck that wasn't added gets advice, unless the error message is enough on its own.
    void eachFailureHasItsAdvice_data()
    {
        QTest::addColumn<DeckFailure>("failure");
        QTest::addColumn<QString>("advice");
        QTest::newRow("no converter") << DeckFailure::NoConverter << "libreoffice.org";
        QTest::newRow("unreadable") << DeckFailure::Unreadable << "opens in PowerPoint or Keynote";
        QTest::newRow("converter failed") << DeckFailure::ConverterFailed << "Try again.";
        QTest::newRow("too many pages") << DeckFailure::TooManyPages << "Split the deck";
        QTest::newRow("render failed") << DeckFailure::RenderFailed << "Export the deck";
        QTest::newRow("store failed") << DeckFailure::StoreFailed << "free space";
        QTest::newRow("not a deck") << DeckFailure::NotADeck << "";
        QTest::newRow("cancelled") << DeckFailure::Cancelled << "";
        QTest::newRow("none") << DeckFailure::None << "";
    }

    void eachFailureHasItsAdvice()
    {
        QFETCH(DeckFailure, failure);
        QFETCH(QString, advice);
        const QString given = deckAdvice(failure);
        QVERIFY2(advice.isEmpty() ? given.isEmpty() : given.contains(advice), qPrintable(given));
    }

    void aTimedOutDeckIsToldToTryAgain()
    {
        QCOMPARE(deckAdvice(DeckFailure::TimedOut),
                 QStringLiteral("LibreOffice's first run after it's installed or updated can be slow. Try again. If it "
                                "times out again, export the deck as a PDF from PowerPoint or Keynote and add the PDF, "
                                "which needs no converter."));
    }

    // An added deck's warnings list the fonts LibreOffice replaced and say why the notes are
    // missing or cut.
    void theWarningsListTheMissingFontsAndNotes()
    {
        const FontReport fonts{{"Brand Sans", "Montserrat Bold"}, {}};
        QCOMPARE(deckWarnings("Sermon.pptx", fonts, "Slides 2 and 3 have notes over 2000 characters."),
                 QStringLiteral("These fonts in the deck aren't installed on this computer, so LibreOffice drew their "
                                "text in another font. Lines may wrap or sit differently than in the deck:\n"
                                "    Brand Sans\n"
                                "    Montserrat Bold\n"
                                "Install them, then re-import the deck. Or export the deck as a PDF on the computer "
                                "that made it, and add the PDF.\n\n"
                                "Slides 2 and 3 have notes over 2000 characters."));
        QCOMPARE(deckWarnings("Sermon.pptx", {{}, "Couldn't check the deck's fonts: it's damaged."}, {}),
                 QStringLiteral("Couldn't check the deck's fonts: it's damaged."));
    }

    // A folder of slide images lists the files it left out, and says once that there are no
    // speaker notes (#515).
    void aFoldersWarningsListTheSkippedFilesAndSayThereAreNoNotes()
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

    // A PowerPoint deck whose package can't be read gives one reason for its fonts and notes.
    void oneReasonForFontsAndNotesIsGivenOnce()
    {
        const QString why = QStringLiteral("LibreOffice took longer than 60 seconds.");
        QCOMPARE(deckWarnings("Sermon.ppt", {{}, "Couldn't check the deck's fonts: " + why},
                              "Couldn't read the deck's notes: " + why),
                 "Couldn't read the deck's fonts or notes: " + why);
        // Different reasons are each listed.
        QCOMPARE(deckWarnings("Sermon.pptx", {{}, "Couldn't check the deck's fonts: it's damaged."},
                              "Couldn't read the deck's notes: one is too long."),
                 QStringLiteral("Couldn't check the deck's fonts: it's damaged.\n\n"
                                "Couldn't read the deck's notes: one is too long."));
    }

    void aCleanDeckHasNoWarnings()
    {
        QCOMPARE(deckWarnings("Sermon.pptx", {}, {}), QString());
    }

    // Visualis reads fonts and notes from PowerPoint decks only. That isn't a warning about a
    // Keynote or OpenDocument deck, or every one of them would come in "with warnings".
    void aDeckWhoseFontsArentReadHasNoWarnings()
    {
        const QString why = QStringLiteral("Visualis reads the fonts and notes of PowerPoint decks only.");
        for (const QString deck : {"Sermon.key", "Sermon.odp"})
            QCOMPARE(deckWarnings(deck, {{}, "Couldn't check the deck's fonts: " + why},
                                  "Couldn't read the deck's notes: " + why),
                     QString());
    }

    // With LibreOffice installed, a synthetic deck goes through the real converter. Set
    // VISUALIS_DECK_SLIDES=40 to time the plan's 40-slide target
    // (docs/benchmarks/2026-12-12-deck-conversion.md).
    void aRealLibreOfficeConvertsASyntheticDeck()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        // Both LibreOffice runs share one time budget, which stays inside Qt Test's 300 s watchdog.
        // A slow LibreOffice then ends this test instead of aborting the whole binary. The 30 s
        // left over covers drawing, storing, and cleanup.
        constexpr qint64 kBudgetMs = 270 * 1000;
        // The setup run includes LibreOffice's cold start, which once took 108 s on the dev Mac,
        // as recorded in docs/benchmarks/2026-12-12-deck-conversion.md.
        constexpr int kSetupTimeoutMs = 200 * 1000;
        constexpr qint64 kMinTimedRunMs = 30 * 1000;
        // Running out of time skips the test only on a Mac this loaded, where it says nothing
        // about the code; #489 saw load averages of 60 to 90. On a quieter Mac it's a hang or a
        // slow scan, and it fails.
        const double heavyLoad = 4.0 * QThread::idealThreadCount();
        const auto atLoad = [heavyLoad](double load) {
            return QString("at a load average of %1 (the test skips above %2)").arg(load, 0, 'f', 1).arg(heavyLoad);
        };
        QElapsedTimer budget;
        budget.start();
        const std::atomic_bool cancel = false;
        const Converter soffice = findConverters(ConverterProbe::system(), cancel).libreOffice;
        if (!soffice.found())
            QSKIP("LibreOffice isn't installed");
        qunsetenv(fakesoffice::kMode);
        const int count = qEnvironmentVariableIsSet("VISUALIS_DECK_SLIDES") ? qEnvironmentVariableIntValue("VISUALIS_DECK_SLIDES") : 3;

        // LibreOffice turns an OpenDocument deck into .pptx, so the timed import reads a .pptx.
        QString pages;
        for (int i = 1; i <= count; ++i)
            pages += QString(R"(<draw:page draw:name="p%1" draw:master-page-name="Default"><draw:frame svg:x="2cm" svg:y="2cm" svg:width="28cm" svg:height="6cm"><draw:text-box><text:p><text:span text:style-name="T1">Slide %1</text:span></text:p><text:p>Synthetic body text for slide %1</text:p></draw:text-box></draw:frame></draw:page>)").arg(i);
        const QString fodp = m_dir.filePath("synthetic.fodp");
        QFile file(fodp);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QString(R"(<?xml version="1.0" encoding="UTF-8"?>
<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.presentation">
<office:font-face-decls><style:font-face style:name="Visualis Missing Font" svg:font-family="&apos;Visualis Missing Font&apos;"/></office:font-face-decls>
<office:automatic-styles><style:style style:name="T1" style:family="text"><style:text-properties style:font-name="Visualis Missing Font"/></style:style><style:page-layout style:name="PM1"><style:page-layout-properties fo:page-width="33.867cm" fo:page-height="19.05cm" style:print-orientation="landscape"/></style:page-layout></office:automatic-styles>
<office:master-styles><style:master-page style:name="Default" style:page-layout-name="PM1"/></office:master-styles>
<office:body><office:presentation>%1</office:presentation></office:body></office:document>
)").arg(pages).toUtf8());
        file.close();
        const ProgramRun toPptx = runProgram(soffice.path, {"--headless", "-env:UserInstallation=" + QUrl::fromLocalFile(m_dir.filePath("setup-profile")).toString(),
                                                            "--convert-to", "pptx", "--outdir", m_dir.path(), fodp},
                                             {.timeoutMs = kSetupTimeoutMs});
        if (toPptx.outcome == ProgramRun::Outcome::TimedOut) {
            const double load = loadAverage();
            const QString why = QString("LibreOffice didn't finish the setup conversion in %1 s, %2").arg(kSetupTimeoutMs / 1000).arg(atLoad(load));
            QVERIFY2(load > heavyLoad, qPrintable(why));
            QSKIP(qPrintable(why));
        }
        QCOMPARE(toPptx.outcome, ProgramRun::Outcome::Finished);
        const QString pptx = m_dir.filePath("synthetic.pptx");
        QVERIFY(QFile::exists(pptx));

        DeckRequest r{pptx, soffice.path, m_media, QSize(1920, 1080), {.fontCacheFolder = m_dir.filePath("fontconfig")}};
        // Timed as DeckImport runs it: the font scan, then convertDeck.
        QElapsedTimer t;
        t.start();
        r.pdf.installedFonts = installedFontFaces(soffice.path);
        const qint64 scanMs = t.elapsed();
        const qint64 timedRunMs = kBudgetMs - budget.elapsed();
        // Never pass a negative timeout. QDeadlineTimer reads it as no deadline, and the watchdog
        // would then abort the binary.
        if (timedRunMs < kMinTimedRunMs) {
            const double load = loadAverage();
            const QString why = QString("The setup and font scan took %1 s (the scan %2 s), %3")
                                    .arg(budget.elapsed() / 1000)
                                    .arg(scanMs / 1000)
                                    .arg(atLoad(load));
            QVERIFY2(load > heavyLoad, qPrintable(why));
            QSKIP(qPrintable(why));
        }
        r.pdf.timeoutMs = int(timedRunMs);
        qint64 pdfMs = 0;
        const DeckResult result = convertDeck(r, cancel, [&](int done, int) {
            if (done == 0)
                pdfMs = t.elapsed();
        });
        const qint64 totalMs = t.elapsed();
        if (result.failure == DeckFailure::TimedOut) {
            const double load = loadAverage();
            const QString why = QString("%1 That was %2.").arg(result.error, atLoad(load));
            QVERIFY2(load > heavyLoad, qPrintable(why));
            QSKIP(qPrintable(why));
        }
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides.size(), count);
        // #484: the check reads the made-up font from the .pptx LibreOffice wrote and reports it.
        QVERIFY2(result.fonts.error.isEmpty(), qPrintable(result.fonts.error));
        QVERIFY2(result.fonts.missing.contains("Visualis Missing Font"), qPrintable(result.fonts.missing.join(", ")));
        qInfo("%d slides: font scan %lld ms (%lld faces), to PDF %lld ms, drawn and stored %lld ms, total %lld ms "
              "(LibreOffice %s)",
              count, scanMs, qlonglong(r.pdf.installedFonts.size()), pdfMs - scanMs, totalMs - pdfMs, totalMs,
              qPrintable(soffice.version));
    }
};

FAKESOFFICE_TEST_MAIN(DeckImportTest, QTEST_MAIN_SETUP())
#include "tst_deckimport.moc"

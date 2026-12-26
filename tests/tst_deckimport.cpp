#include "deck/deckimport.h"
#include "deck/installedfonts.h"
#include "deck/pdfpages.h"
#include "deck/process.h"
#include "fakesoffice.h"
#include "media/mediafiles.h"
#include "syntheticdeck.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <algorithm>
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

// The same slides as LibreOffice draws them (#618): slide1.png and so on in `folder`, each in
// its page's own shape.
void writeFixtureImages(const QString &folder, int blank = 1)
{
    QDir(folder).removeRecursively();
    if (!QDir().mkpath(folder))
        qFatal("couldn't make the image folder");
    int slide = 0;
    const auto save = [&](const QImage &image) {
        if (!image.save(folder + QString("/slide%1.png").arg(++slide)))
            qFatal("couldn't write a slide image");
    };
    QImage wide(kOutput, QImage::Format_RGB32);
    wide.fill(Qt::red);
    QPainter(&wide).fillRect(QRect(0, 90, 320, 90), Qt::blue);
    save(wide);
    QImage narrow(QSize(240, 180), QImage::Format_RGB32);
    narrow.fill(Qt::green);
    save(narrow);
    QImage white(kOutput, QImage::Format_RGB32);
    white.fill(Qt::white);
    for (int i = 0; i < blank; ++i)
        save(white);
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

QByteArray pdfStream(const QByteArray &entries, const QByteArray &content)
{
    return "<< " + entries + " /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream";
}

// Writes a PDF of `objects`, numbered from 1. The first is the catalog.
void writePdfObjects(const QString &path, const QList<QByteArray> &objects)
{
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
        qFatal("couldn't write the PDF");
}

// A 200 by 100 point page, red on the left and blue on the right, whose /Rotate of 90 turns it a
// quarter turn clockwise. Upright, it's red on top and blue below. QPdfWriter can't write /Rotate.
void writeRotatedPdf(const QString &path)
{
    writePdfObjects(path, {"<< /Type /Catalog /Pages 2 0 R >>",
                           "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                           "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Rotate 90 /Contents 4 0 R >>",
                           pdfStream({}, "1 0 0 rg 0 0 100 100 re f 0 0 1 rg 100 0 100 100 re f")});
}

// A 16:9 page that clips to its lower-left corner, draws a half-transparent form there, restores
// the clip and fills itself red. The form saves the graphics state and never restores it, as
// LibreOffice writes a faint picture (#618). That mustn't use up one of the page's own restores.
void writePdfWithAnUnbalancedForm(const QString &path)
{
    writePdfObjects(path, {"<< /Type /Catalog /Pages 2 0 R >>",
                           "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                           "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 320 180] /Contents 4 0 R /Resources << /XObject "
                           "<< /F 5 0 R >> /ExtGState << /G << /ca 0.5 >> >> >> >>",
                           pdfStream({}, "q 0 0 80 60 re W* n q /G gs /F Do Q Q 1 0 0 rg 0 0 320 180 re f"),
                           pdfStream("/Type /XObject /Subtype /Form /BBox [0 0 80 60] /Group << /S /Transparency /CS /DeviceRGB /K true >>",
                                     "q 0 0 80 60 re W* n 0 0 1 rg 0 0 80 60 re f")});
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

// A DeckImport for the fake soffice, which has no fonts. Only the real-LibreOffice test runs
// the real font scan.
struct FakeImport : DeckImport {
    FakeImport() { setFontScan(fakesoffice::noInstalledFonts); }
};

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

    // The fake soffice gets 120 s, not the app's 300 s. Qt Test's watchdog is also 300 s, so a
    // fake that stalls under load fails one test instead of aborting the binary (#497).
    DeckRequest request() const
    {
        return {m_deck, DeckKind::Deck, self(), m_media, kOutput, {.timeoutMs = 120 * 1000}};
    }

    QString images() const { return m_dir.filePath("images"); }

    // Rows for a test that runs on a deck, which the fake soffice turns into images(), and on
    // m_pdf (#344). Both have the same slides.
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
        if (pdf) {
            r.deck = m_pdf;
            r.kind = DeckKind::Pdf;
        }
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
        writeFixtureImages(images());
        m_media = m_dir.filePath("media");
        qputenv(fakesoffice::kMode, "convert");
        qputenv(fakesoffice::kImages, QFile::encodeName(images()));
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

    // Qt PDF draws only the page's content, so the import fills the page white first, as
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

    // #618: CoreGraphics kept the page's clip after such a form, so the slide showed only in a corner.
    void aFormThatDoesntRestoreItsStateDoesntCropThePage()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        writePdfWithAnUnbalancedForm(m_pdf);
        const PdfPages pages(m_pdf);
        QVERIFY2(pages.error().isEmpty(), qPrintable(pages.error()));
        const QImage image = pages.render(0, kOutput);
        QVERIFY(near(image.pixel(300, 20), Qt::red));
        QVERIFY(near(image.pixel(20, 160), Qt::red));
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

    void aDeckBecomesOnePngPerSlideInTheMediaFolder_data() { addSourceRows(); }
    void aDeckBecomesOnePngPerSlideInTheMediaFolder()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QList<std::pair<int, int>> progress;
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(sourceRequest(), cancel, [&](int done, int total) { progress << std::pair{done, total}; });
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
        // The 4:3 slide keeps its shape, with black bars at the sides.
        const QImage narrow(result.slides[1].partial);
        QVERIFY(near(narrow.pixel(160, 90), Qt::green));
        QVERIFY(near(narrow.pixel(160, 2), Qt::green));
        QVERIFY(near(narrow.pixel(10, 90), Qt::black));
        QVERIFY(near(narrow.pixel(310, 90), Qt::black));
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

    void aDeckWithTooManySlidesIsRefusedBeforeAnyIsDrawn_data() { addSourceRows(); }
    void aDeckWithTooManySlidesIsRefusedBeforeAnyIsDrawn()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are counted on macOS only (pdfpages.h)");
#endif
        writeFixturePdf(m_pdf, kMaxDeckSlides - 1);   // two more pages make kMaxDeckSlides + 1
        writeFixtureImages(images(), kMaxDeckSlides - 1);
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
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::oneSlide({"Helvetica", "No Such Font"})));
        DeckRequest r = request();
        r.options.installedFonts = {{"Helvetica", "Regular", 400, false}};
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(r, cancel);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.fonts.missing, QStringList{"No Such Font"});
        QVERIFY2(result.fonts.error.isEmpty(), qPrintable(result.fonts.error));
    }

    // Each slide has its speaker notes for the stage display (#346). The fixture has 3 slides.
    void aConvertedDecksSlidesCarryTheirNotes()
    {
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
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);   // init's deck isn't a real zip
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.slides.size(), 3);
        QVERIFY(result.slides[0].notes.isEmpty());
        QVERIFY(result.notesProblem.startsWith("Couldn't read the deck's notes: "));
    }

    // An image LibreOffice left damaged is its failure, not a file the operator can check.
    void aDamagedSlideImageIsLibreOfficesFailure()
    {
        QFile image(images() + "/slide2.png");
        QVERIFY(image.open(QIODevice::WriteOnly) && image.write("not a PNG") > 0);
        image.close();
        const std::atomic_bool cancel = false;
        const DeckResult result = convertDeck(request(), cancel);
        QCOMPARE(result.failure, DeckFailure::ConverterFailed);
        QVERIFY2(result.error.contains("slide 2"), qPrintable(result.error));
        QVERIFY(partials(m_media).isEmpty());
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
        r.kind = DeckKind::Pdf;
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
        r.kind = DeckKind::Pdf;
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
        FakeImport import;
        QList<DeckImport::Status> statuses;
        connect(&import, &DeckImport::statusChanged, this, [&] { statuses << import.status(); });
        QSignalSpy progress(&import, &DeckImport::progressChanged);
        import.start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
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

    // The import checks against the fonts its scan finds. "Visualis Test Font" is on no Mac, so
    // only the scan can report it as installed.
    void anImportExposesTheMissingFonts()
    {
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::oneSlide({"Visualis Test Font Bold", "No Such Font"})));
        FakeImport import;
        import.setFontScan([](const QString &, const std::atomic_bool *) {
            return QList<FontFace>{{"Visualis Test Font", "Bold", 700, false}};
        });
        import.start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QCOMPARE(import.missingFonts(), QStringList{"No Such Font"});
        QCOMPARE(import.property("missingFonts").toStringList(), QStringList{"No Such Font"});
        QCOMPARE(import.fontCheckError(), QString());

        // The next import starts with an empty list. A deck whose fonts can't be read reports that.
        QFile junk(m_deck);
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("PK synthetic deck");
        junk.close();
        import.start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
        QVERIFY(import.missingFonts().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QVERIFY(import.missingFonts().isEmpty());
        QVERIFY(!import.property("fontCheckError").toString().isEmpty());
    }

    // #518: the import tells the check which LibreOffice version it found. The version decides
    // whether the deck's embedded fonts count.
    void anImportCountsEmbeddedFontsForTheLibreOfficeItFound()
    {
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::withEmbeddedFonts(syntheticdeck::oneSlide({"No Such Font"}),
                                                                              {{"No Such Font", {{"regular", syntheticdeck::eot("No Such Font", "No Such Font")}}}})));
        Converters converters = libreOffice(self());
        converters.libreOffice.version = "26.8.3.1";
        FakeImport import;
        import.start(m_deck, DeckKind::Deck, converters, m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QCOMPARE(import.missingFonts(), QStringList());
    }

    // The slides keep their notes, and the import says why a deck has none (#346), for #348's UI.
    void anImportKeepsTheNotesAndSaysWhyThereAreNone()
    {
        using syntheticdeck::notesPage;
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{notesPage({"One"})}, {}, {}})));
        FakeImport import;
        import.start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QCOMPARE(import.slides().value(0).notes, QStringLiteral("One"));
        QCOMPARE(import.notesProblem(), QString());

        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{notesPage({"One"})}})));
        import.start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Finished, 60000);
        QCOMPARE(import.slides().value(0).notes, QString());
        QVERIFY(!import.property("notesProblem").toString().isEmpty());
    }

    // The operator window and outputs never wait on LibreOffice.
    void startReturnsAtOnceAndCancelStopsAHungConverter()
    {
        qputenv(fakesoffice::kMode, "hang");
        FakeImport import;
        QElapsedTimer t;
        t.start();
        import.start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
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
        FakeImport import;
        import.setTimeout(500);
        import.start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
        QTRY_COMPARE_WITH_TIMEOUT(import.status(), DeckImport::Failed, 60000);
        QCOMPARE(import.failure(), DeckFailure::TimedOut);
        QVERIFY(!import.error().isEmpty());
    }

    // Quitting mid-conversion mustn't wait for the converter to finish.
    void destroyingAnImportStopsItsConverter()
    {
        qputenv(fakesoffice::kMode, "hang");
        auto *import = new FakeImport;
        import->start(m_deck, DeckKind::Deck, libreOffice(self()), m_media, kOutput);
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
        import.start(m_pdf, DeckKind::Pdf, {}, m_media, kOutput);
        QTRY_VERIFY_WITH_TIMEOUT(import.status() != DeckImport::Rendering, 60000);
        QCOMPARE(import.status(), DeckImport::Finished);
        QCOMPARE(statuses, (QList<DeckImport::Status>{DeckImport::Rendering, DeckImport::Finished}));
        QCOMPARE(import.slides().size(), 3);
        QCOMPARE(import.slidesDone(), 3);
        QCOMPARE(import.missingFonts(), QStringList());
        QCOMPARE(import.fontCheckError(), QString());
    }

    void withoutLibreOfficeTheImportFailsAndSaysWhatToInstall()
    {
        DeckImport import;
        import.start(m_deck, DeckKind::Deck, {}, m_media, kOutput);
        QCOMPARE(import.status(), DeckImport::Failed);
        QCOMPARE(import.failure(), DeckFailure::NoConverter);
        QVERIFY2(import.error().contains("LibreOffice"), qPrintable(import.error()));

        // Visualis doesn't drive PowerPoint for Mac yet (#485), so PowerPoint alone isn't enough.
        Converters powerPointOnly;
        powerPointOnly.powerPoint = {Converter::Kind::PowerPoint, "/Applications/Microsoft PowerPoint.app", "16.80"};
        import.start(m_deck, DeckKind::Deck, powerPointOnly, m_media, kOutput);
        QCOMPARE(import.failure(), DeckFailure::NoConverter);
        QVERIFY2(import.error().contains("Install LibreOffice"), qPrintable(import.error()));
    }

    // With LibreOffice installed, a synthetic deck goes through DeckImport as the app runs it: the
    // real font scan, then the real converter. Set VISUALIS_DECK_SLIDES=40 to time the plan's
    // 40-slide target (docs/benchmarks/2026-12-12-deck-conversion.md). The deck also has a hidden
    // slide, which is left out.
    void aRealLibreOfficeConvertsASyntheticDeck()
    {
        // Every step shares this deadline. If the deadline runs out, the test skips. Cancelling
        // the import then takes at most kStopMs, so the test ends inside Qt Test's 300 s watchdog
        // instead of aborting the binary. The test skips rather than fails, because the load
        // average doesn't predict LibreOffice's time. The setup run once took over 200 s at a load
        // average of 15 (#496). The fake soffice tests cover a converter that hangs.
        const QDeadlineTimer deadline(220 * 1000);
        // Stopping LibreOffice takes up to 31 s for runProgram's kill and then ~QProcess's wait,
        // plus the time to finish the slide being drawn.
        constexpr int kStopMs = 45 * 1000;
        const auto outOfTime = [](const QString &what) {
            return QString("%1, at a load average of %2. The test checks LibreOffice's slides only when it finishes in "
                           "time.")
                .arg(what)
                .arg(loadAverage(), 0, 'f', 1);
        };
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
        pages.prepend(R"(<draw:page draw:name="hidden" draw:style-name="hidden" draw:master-page-name="Default"/>)");
        // The first shown slide has a box in its lower right corner, in the theme's color.
        pages.insert(pages.indexOf("</draw:page>"), R"(<draw:rect svg:x="20cm" svg:y="10cm" svg:width="8cm" svg:height="5.75cm"/>)");
        const QString fodp = m_dir.filePath("synthetic.fodp");
        QFile file(fodp);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QString(R"(<?xml version="1.0" encoding="UTF-8"?>
<office:document xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0" xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.presentation">
<office:font-face-decls><style:font-face style:name="Visualis Missing Font" svg:font-family="&apos;Visualis Missing Font&apos;"/></office:font-face-decls>
<office:automatic-styles><style:style style:name="T1" style:family="text"><style:text-properties style:font-name="Visualis Missing Font"/></style:style><style:style style:name="hidden" style:family="drawing-page"><style:drawing-page-properties presentation:visibility="hidden"/></style:style><style:page-layout style:name="PM1"><style:page-layout-properties fo:page-width="33.867cm" fo:page-height="19.05cm" style:print-orientation="landscape"/></style:page-layout></office:automatic-styles>
<office:master-styles><style:master-page style:name="Default" style:page-layout-name="PM1"/></office:master-styles>
<office:body><office:presentation>%1</office:presentation></office:body></office:document>
)").arg(pages).toUtf8());
        file.close();

        const ProgramRun toPptx = runProgram(soffice.path, {"--headless", "-env:UserInstallation=" + QUrl::fromLocalFile(m_dir.filePath("setup-profile")).toString(),
                                                            "--convert-to", "pptx", "--outdir", m_dir.path(), fodp},
                                             {.timeoutMs = int(deadline.remainingTime())});
        if (toPptx.outcome == ProgramRun::Outcome::TimedOut || deadline.hasExpired())
            QSKIP(qPrintable(outOfTime("LibreOffice didn't finish the setup conversion in time")));
        QCOMPARE(toPptx.outcome, ProgramRun::Outcome::Finished);
        const QString pptx = m_dir.filePath("synthetic.pptx");
        QVERIFY(QFile::exists(pptx));

        Converters converters;
        converters.libreOffice = soffice;
        // These hold the real scan's time on its own, for
        // docs/benchmarks/2026-12-12-deck-font-check.md. The import's thread writes them before it
        // queues the result, so the test reads them safely after the result arrives. They're
        // declared before the import. Otherwise the import would outlive them.
        qint64 scanMs = 0;
        qsizetype faces = 0;
        QElapsedTimer t;
        qint64 drawnMs = 0;
        DeckImport import;
        // This is only a fallback, because the cancel below runs first. If cancelling were broken,
        // this still bounds the wait in ~DeckImport.
        import.setTimeout(int(deadline.remainingTime()));
        import.setFontScan([&](const QString &path, const std::atomic_bool *stop) {
            QElapsedTimer scan;
            scan.start();
            QList<FontFace> found = installedFontFaces(path, stop);
            scanMs = scan.elapsed();
            faces = found.size();
            return found;
        });
        connect(&import, &DeckImport::statusChanged, this, [&] {
            if (import.status() == DeckImport::Rendering)
                drawnMs = t.elapsed();
        });
        t.start();
        import.start(pptx, DeckKind::Deck, converters, m_media, QSize(1920, 1080));
        if (!QTest::qWaitFor([&] { return !import.isRunning(); }, deadline)) {
            import.cancel();
            QTRY_VERIFY_WITH_TIMEOUT(!import.isRunning(), kStopMs);
        }
        const qint64 totalMs = t.elapsed();
        // LibreOffice's own timeout starts after the scan, so the cancel usually comes first. On a
        // loaded Mac the timeout can still land before it, which is the same slowness.
        if (import.status() == DeckImport::Cancelled || import.failure() == DeckFailure::TimedOut)
            QSKIP(qPrintable(outOfTime(QString("The import didn't finish in time (%1 s)").arg(totalMs / 1000))));
        QVERIFY2(import.status() == DeckImport::Finished, qPrintable(import.error()));
        QCOMPARE(import.slides().size(), count);
        const QImage first(import.slides()[0].partial);
        QCOMPARE(first.size(), QSize(1920, 1080));
        QVERIFY2(!near(first.pixel(1700, 950), Qt::white), qPrintable(QColor(first.pixel(1700, 950)).name()));
        QVERIFY2(near(first.pixel(1800, 60), Qt::white), qPrintable(QColor(first.pixel(1800, 60)).name()));
        // #484: the check reads the made-up font from the .pptx LibreOffice wrote and reports it.
        QVERIFY2(import.fontCheckError().isEmpty(), qPrintable(import.fontCheckError()));
        QVERIFY2(import.missingFonts().contains("Visualis Missing Font"), qPrintable(import.missingFonts().join(", ")));
        qInfo("%d slides: font scan %lld ms (%lld faces), LibreOffice %lld ms, drawn and stored %lld ms, total %lld ms "
              "(LibreOffice %s)",
              count, scanMs, qlonglong(faces), drawnMs - scanMs, totalMs - drawnMs, totalMs, qPrintable(soffice.version));

        // The macro keeps a 4:3 deck's shape: the import adds black bars and doesn't stretch it.
        QByteArray presentation = ZipReader(pptx).read("ppt/presentation.xml", 1000000);
        static const QRegularExpression size(R"(<p:sldSz [^>]*>)");
        presentation = QString::fromUtf8(presentation).replace(size, R"(<p:sldSz cx="9144000" cy="6858000"/>)").toUtf8();
        QCOMPARE(replaceZipEntry(pptx, "ppt/presentation.xml", presentation), QString());
        DeckRequest narrow{pptx, DeckKind::Deck, soffice.path, m_media, QSize(1920, 1080), {}};
        // An expired deadline fails as TimedOut, which skips.
        narrow.options.timeoutMs = int(std::min<qint64>(60 * 1000, deadline.remainingTime()));
        const DeckResult bars = convertDeck(narrow, cancel);
        if (bars.failure == DeckFailure::TimedOut)
            QSKIP(qPrintable(outOfTime("The 4:3 import didn't finish in time")));
        QVERIFY2(bars.ok(), qPrintable(bars.error));
        const QImage shaped(bars.slides[0].partial);
        QVERIFY(near(shaped.pixel(100, 60), Qt::black));
        QVERIFY(near(shaped.pixel(1820, 60), Qt::black));
        QVERIFY(near(shaped.pixel(1660, 60), Qt::white));

        // LibreOffice raises an error on a damaged deck, which the macro reports as one it can't open.
        QFile damaged(pptx);
        QVERIFY(damaged.resize(damaged.size() / 2));
        narrow.options.timeoutMs = int(std::min<qint64>(60 * 1000, deadline.remainingTime()));
        const DeckResult refused = convertDeck(narrow, cancel);
        if (refused.failure == DeckFailure::TimedOut)
            QSKIP(qPrintable(outOfTime("The damaged deck's import didn't finish in time")));
        QCOMPARE(refused.failure, DeckFailure::Unreadable);
    }
};

FAKESOFFICE_TEST_MAIN(DeckImportTest, QTEST_MAIN_SETUP())
#include "tst_deckimport.moc"

#include "deck/deckimport.h"
#include "deck/pdfpages.h"
#include "deck/slideimages.h"
#include "media/mediafiles.h"
#include "media/medialimits.h"

#include <QBuffer>
#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace visualis;

namespace visualis {

namespace {

// One slide image drawn at the output size, or the reason it couldn't be drawn.
struct DrawnSlide {
    QImage image;
    DeckFailure failure = DeckFailure::None;
    QString error;
};

// Draws and writes slides 0 to `total` - 1. If any slide fails, removes the slides it wrote.
DeckResult renderSlides(int total, const std::function<DrawnSlide(int index)> &draw, const DeckRequest &request,
                        const std::atomic_bool &cancel, const std::function<void(int done, int total)> &onPage)
{
    QList<DeckSlide> slides;
    auto removeWritten = qScopeGuard([&] {
        for (const DeckSlide &slide : std::as_const(slides))
            QFile::remove(slide.partial);
    });
    if (onPage)
        onPage(0, total);
    for (int i = 0; i < total; ++i) {
        if (cancel)
            return {{}, DeckFailure::Cancelled, QStringLiteral("Cancelled.")};
        const DrawnSlide drawn = draw(i);
        if (drawn.image.isNull())
            return {{}, drawn.failure, drawn.error};
        const QImage image = drawn.image.convertToFormat(QImage::Format_RGB888);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "PNG"))
            return {{}, DeckFailure::RenderFailed, QStringLiteral("Slide %1 couldn't be saved as PNG.").arg(i + 1)};
        const PartialCopy written = writeToPartial(png, request.mediaFolder, kDeckSlideExtension);
        if (!written.ok())
            return {{}, DeckFailure::StoreFailed, QStringLiteral("Slide %1 couldn't be written: %2").arg(i + 1).arg(written.error)};
        slides << DeckSlide{written.hash, written.path, image.size()};
        if (onPage)
            onPage(i + 1, total);
    }
    removeWritten.dismiss();
    return {slides, DeckFailure::None, QString()};
}

// Draws and writes every page of the PDF at `pdf`, unless it has no pages or more than the cap.
DeckResult slidesFromPdf(const QString &pdf, const DeckRequest &request, const std::atomic_bool &cancel,
                         const std::function<void(int done, int total)> &onPage)
{
    const PdfPages pages(pdf);
    if (!pages.error().isEmpty())
        return {{}, DeckFailure::RenderFailed, pages.error()};
    if (pages.count() == 0)
        return {{}, DeckFailure::RenderFailed, QStringLiteral("The presentation has no slides.")};
    if (pages.count() > kMaxDeckSlides)
        return {{}, DeckFailure::TooManyPages,
                QStringLiteral("The presentation has %1 slides; Visualis takes at most %2.").arg(pages.count()).arg(kMaxDeckSlides)};
    const auto draw = [&](int i) -> DrawnSlide {
        if (QImage image = pages.render(i, request.outputSize); !image.isNull())
            return {image};
        return {{}, DeckFailure::RenderFailed, QStringLiteral("Slide %1 couldn't be drawn.").arg(i + 1)};
    };
    return renderSlides(pages.count(), draw, request, cancel, onPage);
}

// The image at `path` scaled to fit inside `size` and centred on black, as PdfPages draws a page.
DrawnSlide fittedImage(const QString &path, QSize size)
{
    // Checked before opening the file. Opening an iCloud file that isn't downloaded blocks, and a
    // cancel can't interrupt it.
    if (const QString blocks = readWouldBlock(path); !blocks.isEmpty())
        return {{}, DeckFailure::Unreadable, QStringLiteral("\"%1\" couldn't be read: %2.").arg(QFileInfo(path).fileName(), blocks)};
    QImageReader reader(path);
    // The media import's limit, so an image that imports as media also imports as a slide.
    reader.setAllocationLimit(medialimits::kImageAllocationMb);
    reader.setAutoTransform(true);   // a JPEG's EXIF rotation
    // The reader decodes a JPEG larger than the output at the scaled size. It scales before it
    // rotates the image, so the scaled size is in stored orientation.
    if (const QSize stored = reader.size(); stored.isValid()) {
        const bool turned = reader.transformation() & QImageIOHandler::TransformationRotate90;
        const QSize shown = turned ? stored.transposed() : stored;
        if (const QSize fitted = shown.scaled(size, Qt::KeepAspectRatio); fitted.width() < shown.width())
            reader.setScaledSize(turned ? fitted.transposed() : fitted);
    }
    QImage source = reader.read();
    if (source.isNull())
        return {{}, DeckFailure::Unreadable,
                QStringLiteral("\"%1\" couldn't be read: %2.").arg(QFileInfo(path).fileName(), reader.errorString())};
    // QPainter doesn't convert colour spaces, so a Display P3 or Adobe RGB export would look
    // duller on the output.
    if (const QColorSpace space = source.colorSpace(); space.isValid() && space != QColorSpace::SRgb)
        source.convertToColorSpace(QColorSpace::SRgb);
    QImage image(size, QImage::Format_RGB32);
    if (image.isNull())
        return {{}, DeckFailure::RenderFailed, QStringLiteral("\"%1\" couldn't be drawn.").arg(QFileInfo(path).fileName())};
    image.fill(Qt::black);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QSize fitted = source.size().scaled(size, Qt::KeepAspectRatio);
    painter.drawImage(QRect(QPoint((size.width() - fitted.width()) / 2, (size.height() - fitted.height()) / 2), fitted),
                      source);
    return {image};
}

// A folder of slide images (#515), with one slide per PNG or JPEG in natural name order. The
// result names the other files, which are skipped. The slides have no speaker notes.
DeckResult slidesFromImages(const DeckRequest &request, const std::atomic_bool &cancel,
                            const std::function<void(int done, int total)> &onPage)
{
    const SlideImageFolder folder = listSlideImages(request.deck);
    const QString name = QFileInfo(request.deck).fileName();
    if (folder.images.isEmpty())
        return {{}, DeckFailure::NotADeck, QStringLiteral("\"%1\" has no PNG or JPEG slide images.").arg(name)};
    if (folder.images.size() > kMaxDeckSlides)
        return {{}, DeckFailure::TooManyPages,
                QStringLiteral("\"%1\" has %2 slide images; Visualis takes at most %3.")
                    .arg(name)
                    .arg(folder.images.size())
                    .arg(kMaxDeckSlides)};
    const auto draw = [&](int i) { return fittedImage(folder.images[i], request.outputSize); };
    DeckResult result = renderSlides(int(folder.images.size()), draw, request, cancel, onPage);
    result.skipped = folder.skipped;
    return result;
}

// Gives each slide its notes when there's one set of notes per slide, and returns which slides'
// notes were cut or couldn't be read, if any. Otherwise returns why the slides have none. Wrong
// notes on the stage display are worse than none.
QString placeNotes(QList<DeckSlide> &slides, const NotesReport &notes)
{
    if (!notes.error.isEmpty())
        return notes.error;
    if (notes.notes.size() != slides.size())
        return QStringLiteral("The deck shows %1 slides but LibreOffice made %2, so its notes were left out.")
            .arg(notes.notes.size())
            .arg(slides.size());
    for (qsizetype i = 0; i < slides.size(); ++i)
        slides[i].notes = notes.notes[i];
    return notes.warning;
}

// LibreOffice draws the slides, or converts the deck to a PDF whose pages become the slides. The slides keep the deck's notes.
DeckResult slidesThroughLibreOffice(const DeckRequest &request, const std::atomic_bool &cancel,
                                    const std::function<void(int done, int total)> &onPage)
{
    const QTemporaryDir work;
    if (!work.isValid())
        return {{}, DeckFailure::ConverterFailed, QStringLiteral("No temporary folder for LibreOffice: %1").arg(work.errorString())};
    // Stores what `conversion` made, unless it failed.
    const auto store = [](const auto &conversion, const auto &slidesOf) -> DeckResult {
        if (!conversion.ok())
            return {{}, conversion.failure, conversion.error};
        DeckResult result = slidesOf();
        if (!result.ok())
            return result;
        result.fonts = conversion.fonts;
        result.notesProblem = placeNotes(result.slides, conversion.notes);
        return result;
    };
    if (request.route == DeckRoute::ThroughPdf) {
        const PdfConversion made = convertToPdf(request.soffice, request.deck, work.path(), request.pdf, &cancel);
        return store(made, [&] { return slidesFromPdf(made.pdf, request, cancel, onPage); });
    }
    const ImageConversion made = convertToImages(request.soffice, request.deck, work.path(), request.pdf,
                                                 {.size = request.outputSize, .maxSlides = kMaxDeckSlides}, &cancel);
    return store(made, [&]() -> DeckResult {
        if (made.images.isEmpty())
            return {{}, DeckFailure::RenderFailed, QStringLiteral("The presentation has no slides.")};
        const auto draw = [&](int i) { return fittedImage(made.images[i], request.outputSize); };
        return renderSlides(int(made.images.size()), draw, request, cancel, onPage);
    });
}

} // namespace

DeckResult convertDeck(const DeckRequest &request, const std::atomic_bool &cancel,
                       const std::function<void(int done, int total)> &onPage)
{
    // This is checked first, so a media folder that can't be written to fails before LibreOffice runs.
    if (partialFolder(request.mediaFolder, true).isEmpty())
        return {{}, DeckFailure::StoreFailed, QStringLiteral("The library's media folder can't be written to.")};
    const DeckStamp source = stampOf(request.deck);
    // The user moved or deleted the deck after choosing it or before a re-import, or replaced it
    // with something of another kind.
    if (source.isNull() || deckKindOf(request.deck, QFileInfo(request.deck).isDir()) != request.kind)
        return {{}, DeckFailure::Unreadable,
                QStringLiteral("\"%1\" couldn't be found.").arg(QFileInfo(request.deck).fileName())};
    DeckResult result = request.kind == DeckKind::SlideImages ? slidesFromImages(request, cancel, onPage)
                        : request.kind == DeckKind::Pdf       ? slidesFromPdf(request.deck, request, cancel, onPage)
                                                              : slidesThroughLibreOffice(request, cancel, onPage);
    result.source = source;
    return result;
}

} // namespace visualis

DeckImport::DeckImport(QObject *parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
}

DeckImport::~DeckImport()
{
    m_cancel = true;   // so the pool's wait below doesn't sit out a slow LibreOffice
}

void DeckImport::start(const QString &deck, DeckKind kind, const Converters &converters, const QString &mediaFolder,
                       QSize outputSize, DeckRoute route)
{
    if (isRunning())
        return;
    m_cancel = false;
    m_slides.clear();
    m_fonts = {};
    m_notesProblem.clear();
    m_source = {};
    m_slidesDone = 0;
    m_slideCount = 0;
    m_skipped.clear();
    emit progressChanged();
    const bool needsConverter = kind == DeckKind::Deck;
    if (needsConverter && !converters.libreOffice.found()) {
        // Visualis doesn't drive PowerPoint for Mac yet (#485).
        setStatus(Failed, DeckFailure::NoConverter,
                  converters.powerPoint.found()
                      ? QStringLiteral("Visualis can't convert decks with PowerPoint yet. Install LibreOffice to convert decks.")
                      : QStringLiteral("Converting a deck needs LibreOffice, which isn't installed."));
        return;
    }
    setStatus(needsConverter ? Converting : Rendering);

    DeckRequest request{deck, kind, route, converters.libreOffice.path, mediaFolder, outputSize,
                        {.timeoutMs = m_timeoutMs,
                         .fontCacheFolder = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                            + QStringLiteral("/fontconfig"),
                         .libreOfficeVersion = converters.libreOffice.version}};
    m_pool.start([this, request = std::move(request), scan = m_fontScan]() mutable {
        if (fontsAreChecked(request.deck))
            request.pdf.installedFonts = scan(request.soffice, &m_cancel);
        const auto onPage = [this](int done, int total) {
            QMetaObject::invokeMethod(this, [this, done, total] {
                if (m_status == Converting)
                    setStatus(Rendering);
                m_slidesDone = done;
                m_slideCount = total;
                emit progressChanged();
            }, Qt::QueuedConnection);
        };
        DeckResult result = convertDeck(request, m_cancel, onPage);
        // Qt queues this call to this object's thread. The pool is destroyed first, so this object still exists.
        QMetaObject::invokeMethod(this, [this, result = std::move(result)]() mutable { finish(std::move(result)); },
                                  Qt::QueuedConnection);
    });
}

void DeckImport::cancel()
{
    m_cancel = true;
}

void DeckImport::finish(DeckResult result)
{
    if (!result.ok()) {
        setStatus(result.failure == DeckFailure::Cancelled ? Cancelled : Failed, result.failure, result.error);
        return;
    }
    m_slides = std::move(result.slides);
    m_fonts = std::move(result.fonts);
    m_notesProblem = std::move(result.notesProblem);
    m_source = result.source;
    m_skipped = std::move(result.skipped);
    setStatus(Finished);
}

void DeckImport::setStatus(Status status, DeckFailure failure, const QString &error)
{
    m_status = status;
    m_failure = failure;
    m_error = error;
    emit statusChanged();
}

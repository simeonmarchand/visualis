#include "deck/deckimport.h"
#include "deck/pdfpages.h"
#include "media/mediafiles.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace visualis;

namespace visualis {

namespace {

DeckResult failed(QList<DeckSlide> &written, DeckFailure failure, const QString &error)
{
    for (const DeckSlide &slide : std::as_const(written))
        QFile::remove(slide.partial);
    return {{}, failure, error};
}

} // namespace

DeckResult convertDeck(const DeckRequest &request, const std::atomic_bool &cancel,
                       const std::function<void(int done, int total)> &onPage)
{
    QList<DeckSlide> slides;
    const QTemporaryDir work;
    if (!work.isValid())
        return failed(slides, DeckFailure::ConverterFailed, QStringLiteral("No temporary folder for LibreOffice: %1").arg(work.errorString()));
    PdfOptions pdfOptions = request.pdf;
    pdfOptions.cancel = &cancel;
    const PdfConversion pdf = convertToPdf(request.soffice, request.deck, work.path(), pdfOptions);
    if (!pdf.ok())
        return failed(slides, pdf.failure, pdf.error);

    const PdfPages pages(pdf.pdf);
    if (!pages.error().isEmpty())
        return failed(slides, DeckFailure::RenderFailed, pages.error());
    const int total = pages.count();
    if (total == 0)
        return failed(slides, DeckFailure::RenderFailed, QStringLiteral("The deck has no slides."));
    if (total > kMaxDeckSlides)
        return failed(slides, DeckFailure::TooManyPages,
                      QStringLiteral("The deck has %1 slides; Visualis takes at most %2.").arg(total).arg(kMaxDeckSlides));
    if (partialFolder(request.mediaFolder, true).isEmpty())
        return failed(slides, DeckFailure::StoreFailed, QStringLiteral("The library's media folder can't be written to."));
    if (onPage)
        onPage(0, total);

    for (int i = 0; i < total; ++i) {
        if (cancel)
            return failed(slides, DeckFailure::Cancelled, QStringLiteral("Cancelled."));
        const QImage image = pages.render(i, request.outputSize).convertToFormat(QImage::Format_RGB888);
        if (image.isNull())
            return failed(slides, DeckFailure::RenderFailed, QStringLiteral("Slide %1 couldn't be drawn.").arg(i + 1));
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "PNG"))
            return failed(slides, DeckFailure::RenderFailed, QStringLiteral("Slide %1 couldn't be saved as PNG.").arg(i + 1));

        DeckSlide slide{QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha256).toHex()),
                        newPartialPath(request.mediaFolder, QStringLiteral(".png")), QString(), image.size()};
        QFile file(slide.partial);
        if (!file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.flush()) {
            const QString why = file.errorString();
            file.remove();
            return failed(slides, DeckFailure::StoreFailed, QStringLiteral("Slide %1 couldn't be written: %2").arg(i + 1).arg(why));
        }
        file.close();
        slides << slide;
        if (onPage)
            onPage(i + 1, total);
    }
    return {slides, DeckFailure::None, QString()};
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

void DeckImport::start(const QString &deck, const Converters &converters, const QString &mediaFolder, QSize outputSize)
{
    if (m_status == Converting || m_status == Rendering)
        return;
    m_cancel = false;
    m_slides.clear();
    m_slidesDone = 0;
    m_slideCount = 0;
    emit progressChanged();
    if (!converters.libreOffice.found()) {
        // PowerPoint for Mac isn't driven yet (#485).
        setStatus(Failed, DeckFailure::NoConverter,
                  converters.powerPoint.found()
                      ? QStringLiteral("Visualis can't convert decks with PowerPoint yet. Install LibreOffice to convert decks.")
                      : QStringLiteral("Converting a deck needs LibreOffice, which isn't installed."));
        return;
    }
    setStatus(Converting);

    DeckRequest request{deck, converters.libreOffice.path, mediaFolder, outputSize,
                        {.timeoutMs = m_timeoutMs,
                         .fontCacheFolder = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                            + QStringLiteral("/fontconfig")}};
    m_pool.start([this, request = std::move(request)] {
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
        QMetaObject::invokeMethod(this, [this, result = std::move(result), folder = request.mediaFolder]() mutable {
            finish(std::move(result), folder);
        }, Qt::QueuedConnection);
    });
}

void DeckImport::cancel()
{
    m_cancel = true;
}

void DeckImport::finish(DeckResult result, const QString &mediaFolder)
{
    if (!result.ok()) {
        setStatus(result.failure == DeckFailure::Cancelled ? Cancelled : Failed, result.failure, result.error);
        return;
    }
    // Only the GUI thread publishes, as for media imports (mediafiles.h), so publishing and
    // deleting a file can't race.
    for (qsizetype i = 0; i < result.slides.size(); ++i) {
        DeckSlide &slide = result.slides[i];
        const QString file = mediaFileFor(slide.contentHash, QStringLiteral("png"));
        const Publish published = publishPartial(slide.partial, mediaFolder, file);
        if (!published.ok()) {
            for (qsizetype rest = i; rest < result.slides.size(); ++rest)
                QFile::remove(result.slides[rest].partial);
            setStatus(Failed, DeckFailure::StoreFailed,
                      QStringLiteral("Slide %1 couldn't be stored: %2").arg(i + 1).arg(published.error));
            return;
        }
        slide.partial.clear();
        slide.file = file;
    }
    m_slides = std::move(result.slides);
    setStatus(Finished);
}

void DeckImport::setStatus(Status status, DeckFailure failure, const QString &error)
{
    m_status = status;
    m_failure = failure;
    m_error = error;
    emit statusChanged();
}

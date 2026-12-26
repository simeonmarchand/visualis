#include "deck/pdfpages.h"

#include <QPainter>
#include <QPdfDocument>

namespace visualis {

struct PdfPages::Document {
    QPdfDocument pdf;
};

PdfPages::PdfPages(const QString &path)
    : m_document(std::make_unique<Document>())
{
    // A PDF with only an owner password opens without one.
    switch (m_document->pdf.load(path)) {
    case QPdfDocument::Error::None:
        return;
    case QPdfDocument::Error::IncorrectPassword:
    case QPdfDocument::Error::UnsupportedSecurityScheme:
        m_error = QStringLiteral("The PDF is password-protected.");
        break;
    default:
        m_error = QStringLiteral("The PDF couldn't be read.");
        break;
    }
    m_document.reset();
}

PdfPages::~PdfPages() = default;

int PdfPages::count() const
{
    return m_document ? m_document->pdf.pageCount() : 0;
}

QImage PdfPages::render(int index, QSize size) const
{
    if (!m_document || index < 0 || index >= count() || size.isEmpty())
        return {};
    // The page's size as shown, after its /Rotate.
    const QSizeF points = m_document->pdf.pagePointSize(index);
    if (points.isEmpty())
        return {};
    const QSize fitted = points.scaled(size, Qt::KeepAspectRatio).toSize().expandedTo({1, 1});
    const QImage page = m_document->pdf.render(index, fitted);
    QImage image(size, QImage::Format_RGB32);
    if (page.isNull() || image.isNull())
        return {};
    image.fill(Qt::black);
    QPainter painter(&image);
    const QRect box(QPoint((size.width() - fitted.width()) / 2, (size.height() - fitted.height()) / 2), fitted);
    // Qt PDF draws only the page's content, on a transparent image. PDF viewers show a page on white.
    painter.fillRect(box, Qt::white);
    painter.drawImage(box.topLeft(), page);
    return image;
}

} // namespace visualis

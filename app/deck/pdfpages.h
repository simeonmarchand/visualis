#pragma once

#include <QImage>
#include <QSize>
#include <QString>

#include <memory>

namespace visualis {

// A PDF's pages drawn as slide images (#343). Qt PDF draws them, with PDFium (pdfpages_qtpdf.cpp).
// CoreGraphics, used before, cropped some of LibreOffice's slides. LibreOffice writes some form
// XObjects with a q and no Q, and CoreGraphics then left the page's own clip in place (#618).
// Builds for other platforms don't have Qt PDF yet, and pdfpages_other.cpp reports that as an
// error. Use one instance on one thread at a time.
class PdfPages
{
public:
    explicit PdfPages(const QString &path);
    ~PdfPages();
    PdfPages(const PdfPages &) = delete;
    PdfPages &operator=(const PdfPages &) = delete;

    // Empty when the file opened. Otherwise, the reason it didn't open, shown to the operator.
    QString error() const { return m_error; }
    int count() const;
    // Page `index`, counted from 0, scaled to fit inside `size` and centred on black, so a 4:3
    // deck gets bars on a 16:9 output. The image is opaque. Returns a null image when `index`
    // is out of range.
    QImage render(int index, QSize size) const;

private:
    struct Document;
    std::unique_ptr<Document> m_document;
    QString m_error;
};

} // namespace visualis

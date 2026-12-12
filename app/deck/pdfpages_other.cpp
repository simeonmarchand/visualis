#include "deck/pdfpages.h"

namespace visualis {

struct PdfPages::Document {};

PdfPages::PdfPages(const QString &)
    : m_error(QStringLiteral("Visualis can't draw PDF pages on this platform yet."))
{
}

PdfPages::~PdfPages() = default;

int PdfPages::count() const
{
    return 0;
}

QImage PdfPages::render(int, QSize) const
{
    return {};
}

} // namespace visualis

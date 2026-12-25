#include "output/scrollline.h"

#include "output/regionlayout.h"

#include <QFontMetricsF>
#include <QTextLayout>

#include <algorithm>
#include <cmath>

namespace visualis {

namespace {

// Returns the size of `text` on one line, as QML's Text draws it without wrapping.
QSizeF lineSize(const RegionLayout &layout, const QString &text, int pixelSize)
{
    QTextLayout line(text);
    layout.prepare(line, pixelSize, {}, /*asOutput=*/true);
    line.beginLayout();
    QTextLine only = line.createLine();
    only.setLineWidth(1 << 24);   // wider than any text
    line.endLayout();
    return {only.naturalTextWidth(), only.height()};
}

// Returns enough spaces for a gap of about three ems. It doesn't use em spaces, because some fonts draw them narrow. The
// number of spaces doesn't depend on the text's size, so every view has the same line.
QString gapIn(const RegionLayout &layout, double letterSpacing)
{
    constexpr int kEm = 1000;
    QFont font = layout.font(kEm);
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    const double space = std::max(QFontMetricsF(font).horizontalAdvance(QLatin1Char(' ')) + letterSpacing * kEm, 0.1 * kEm);
    return QString(int(std::ceil(3 * kEm / space)), QLatin1Char(' '));
}

} // namespace

ScrollLine scrollLine(const ContentRegion &region, QSizeF viewSize)
{
    QStringList lines;
    for (const QString &line : QString(region.text).replace(QChar::LineSeparator, QLatin1Char('\n')).split(QLatin1Char('\n'))) {
        if (const QString words = line.trimmed(); !words.isEmpty())
            lines << words;
    }
    const RegionLayout layout = RegionLayout::asText(region.style, viewSize);
    const QString text = lines.join(gapIn(layout, region.style.letterSpacing));
    const int full = layout.pixelSize(region.style.maxSize);
    const auto fits = [&](int size) { return lineSize(layout, text, size).height() <= layout.area().height(); };
    return {text, fits(full) ? full : largestThat(fits, 1, full)};
}

double scrollPassMs(const ContentRegion &region, QSizeF outputSize)
{
    if (!region.scrolls() || outputSize.isEmpty())
        return 0;
    const RegionLayout layout = RegionLayout::asText(region.style, outputSize);
    const ScrollLine line = scrollLine(region, outputSize);
    const double path = lineSize(layout, line.text, line.pixelSize).width() + layout.area().width();
    return path / (region.style.scroll.speed * outputSize.width()) * 1000;
}

} // namespace visualis

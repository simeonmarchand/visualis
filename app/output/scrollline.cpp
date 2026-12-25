#include "output/scrollline.h"

#include "output/regionlayout.h"

#include <QTextLayout>

namespace visualis {

namespace {

RegionLayout layoutOf(const ContentRegion &region, QSizeF size)
{
    RegionLayout layout(region.style, size);
    layout.setFontFamily(region.style.fontFamily);   // "" is a family of its own for QML's Text
    return layout;
}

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

} // namespace

bool textScrolls(const ContentRegion &region)
{
    return region.style.scroll.enabled() && !region.styled && !region.text.trimmed().isEmpty();
}

ScrollLine scrollLine(const ContentRegion &region, QSizeF viewSize)
{
    QStringList lines;
    for (const QString &line : QString(region.text).replace(QChar::LineSeparator, QLatin1Char('\n')).split(QLatin1Char('\n'))) {
        if (const QString words = line.trimmed(); !words.isEmpty())
            lines << words;
    }
    const RegionLayout layout = layoutOf(region, viewSize);
    ScrollLine out{lines.join(QString(3, QChar(0x2003))), layout.pixelSize(region.style.maxSize),   // three em spaces
                   region.style.scroll.direction == ScrollDirection::Right};
    const auto fits = [&](int size) { return lineSize(layout, out.text, size).height() <= layout.area().height(); };
    if (fits(out.pixelSize))
        return out;
    int size = 1;
    while (out.pixelSize - size > 1) {
        const int middle = (size + out.pixelSize) / 2;
        (fits(middle) ? size : out.pixelSize) = middle;
    }
    out.pixelSize = size;
    return out;
}

double scrollPassMs(const ContentRegion &region, QSizeF outputSize)
{
    if (!textScrolls(region) || outputSize.isEmpty())
        return 0;
    const RegionLayout layout = layoutOf(region, outputSize);
    const ScrollLine line = scrollLine(region, outputSize);
    const double path = lineSize(layout, line.text, line.pixelSize).width() + layout.area().width();
    return path / (region.style.scroll.speed * outputSize.width()) * 1000;
}

} // namespace visualis

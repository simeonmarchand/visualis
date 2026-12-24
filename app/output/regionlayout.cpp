#include "output/regionlayout.h"

#include <QHash>
#include <QRegularExpression>
#include <QTextCharFormat>
#include <QTextOption>

#include <algorithm>
#include <cmath>

namespace visualis {

QSize measuringSize(qreal aspect)
{
    return std::isfinite(aspect) && aspect > 0 ? QSize(qMax(1, qRound(1080 * aspect)), 1080) : QSize();
}

RegionLayout::RegionLayout(const RegionStyle &style, QSize outputSize)
    : m_lineHeight(style.lineHeight), m_outputHeight(outputSize.height())
{
    const double width = outputSize.width() * style.frame.width();
    const double height = outputSize.height() * style.frame.height();
    // This is the box's padding, capped so that some of the frame is left. It matches padPx in
    // RegionBox.qml.
    const double padding = std::min(std::round(m_outputHeight * style.boxPadding()),
                                    std::floor(std::max(0.0, std::min(width, height) - 2) / 2));
    m_area = QSizeF(width - 2 * padding, height - 2 * padding);

    if (!style.fontFamily.isEmpty())
        m_font.setFamily(style.fontFamily);
    m_font.setWeight(QFont::Weight(style.weight));
    m_font.setItalic(style.italic);
    m_font.setUnderline(style.underline);
    m_font.setStrikeOut(style.strikeout);
    m_font.setCapitalization(QFont::Capitalization(style.fontCapitalization()));
    // The output bases letter spacing on the size that the text would have before it shrinks.
    m_font.setLetterSpacing(QFont::AbsoluteSpacing, pixelSize(style.maxSize) * style.letterSpacing);
}

int RegionLayout::pixelSize(double size) const
{
    return std::max(1, int(std::round(m_outputHeight * size)));
}

RegionLayout::Drawn RegionLayout::draw(const QString &text, int pixelSize, const QList<QTextLayout::FormatRange> &formats,
                                       bool asOutput) const
{
    QFont font = m_font;
    font.setPixelSize(pixelSize);
    QTextLayout layout(text, font);
    layout.setFormats(formats);
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    option.setUseDesignMetrics(asOutput);
    layout.setTextOption(option);

    double height = 0;
    double widest = 0;
    int lines = 0;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(m_area.width());
        height += line.height() * m_lineHeight;   // as Text's proportional lineHeight
        widest = std::max(widest, line.naturalTextWidth());
        if (++lines > 1 && height > m_area.height())
            return {false, true};
    }
    layout.endLayout();
    const bool tooWide = widest > m_area.width();
    return {!tooWide && height <= m_area.height(), lines == 1 && tooWide};
}

namespace {

struct MarkedText {
    QString text;
    QList<QTextLayout::FormatRange> formats;
};

// Parses `styled` the way QML's Text.StyledText does. A run of spaces becomes one space. The tags that
// scripture's expansion writes (<font size>, <i>, <br>) become formats and line breaks. Colors are skipped
// because they don't change the layout. `fullPixelSize` is the text's size before it shrinks. Text.Fit
// keeps <font size> text at its share of that size, however small the surrounding text gets.
MarkedText readStyled(const QString &styled, int fullPixelSize)
{
    static const QRegularExpression token(
        QStringLiteral("<br>|<(/?)(i|font)(?: size=\"([12])\")?[^>]*>|&(amp|lt|gt|quot);|\\s+"),
        QRegularExpression::UseUnicodePropertiesOption);
    static const QHash<QString, QChar> entities{{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}};
    MarkedText out;
    QList<QTextCharFormat> open;
    bool afterSpace = true;    // a space here is dropped
    bool spaceWaiting = false;   // written before the next text, so the end has none
    const auto write = [&](QStringView text) {
        if (text.isEmpty() && !spaceWaiting)
            return;
        const int from = int(out.text.size());
        if (spaceWaiting)
            out.text += QLatin1Char(' ');
        spaceWaiting = false;
        afterSpace = text.isEmpty();
        out.text += text;
        if (!open.isEmpty())
            out.formats.append({from, int(out.text.size()) - from, open.last()});
    };
    qsizetype at = 0;
    for (auto it = token.globalMatch(styled); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > at)
            write(QStringView(styled).mid(at, m.capturedStart() - at));
        at = m.capturedEnd();
        if (m.captured().startsWith(QLatin1Char('<')))
            write({});   // a space before a tag is drawn as the text before it
        if (m.hasCaptured(4)) {
            write(QStringView(&*entities.constFind(m.captured(4)), 1));
        } else if (m.captured() == QLatin1String("<br>")) {
            out.text += QChar(QChar::LineSeparator);
            spaceWaiting = false;
            afterSpace = true;
        } else if (!m.hasCaptured(2)) {
            spaceWaiting = !afterSpace;
        } else if (!m.captured(1).isEmpty()) {
            if (!open.isEmpty())
                open.removeLast();
        } else {
            QTextCharFormat format = open.isEmpty() ? QTextCharFormat() : open.last();
            if (m.captured(2) == QLatin1String("i"))
                format.setFontItalic(true);
            else if (m.hasCaptured(3))   // StyledText's sizes 1 and 2
                format.setProperty(QTextFormat::FontPixelSize,
                                   qRound(fullPixelSize * (m.captured(3) == QLatin1String("1") ? 0.7 : 0.8)));
            open << format;
        }
    }
    if (at < styled.size())
        write(QStringView(styled).mid(at));
    return out;
}

} // namespace

bool textIsCut(const ContentRegion &region, QSize outputSize)
{
    RegionLayout layout(region.style, outputSize);
    if (layout.area().isEmpty())
        return !region.text.isEmpty();
    layout.setFontFamily(region.style.fontFamily);   // Text takes "" as a family of its own, not as the app's font
    const int full = layout.pixelSize(region.style.maxSize);
    // Text.Fit starts from the full size, so a smallest size above the full size has no effect.
    const int smallest = std::min(layout.pixelSize(region.style.minSize), full);

    MarkedText marked;
    if (region.styled)
        marked = readStyled(region.text, full);
    else
        marked.text = QString(region.text).replace(QLatin1Char('\n'), QChar(QChar::LineSeparator));
    // Text draws no empty line after a break at the very end.
    if (marked.text.endsWith(QChar(QChar::LineSeparator)))
        marked.text.chop(1);

    const auto drawnAt = [&](int pixelSize) { return layout.draw(marked.text, pixelSize, marked.formats, true); };
    if (!drawnAt(smallest).cut)
        return false;
    // Verse numbers don't shrink, so the lines can break better at a size above the smallest. Text.Fit
    // tries the full size first. It then repeatedly halves the distance to the smallest size and keeps a
    // size that fits.
    double size = full;
    for (int tried = 0; int(size) > smallest; size = (smallest + size) / 2) {
        if (int(size) != tried && drawnAt(int(size)).fits)
            return false;
        tried = int(size);
    }
    return true;
}

} // namespace visualis

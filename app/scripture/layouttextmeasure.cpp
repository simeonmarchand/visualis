#include "scripture/layouttextmeasure.h"

#include <QHash>
#include <QRegularExpression>
#include <QTextCharFormat>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>

namespace visualis {

LayoutTextMeasure::LayoutTextMeasure(const RegionStyle &style, QSize outputSize)
    : m_lineHeight(style.lineHeight), m_outputHeight(outputSize.height())
{
    const double width = outputSize.width() * style.frame.width();
    const double height = outputSize.height() * style.frame.height();
    // The box's padding, capped so some of the frame is left. Matches padPx in RegionBox.qml.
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
    // The output spaces letters by the size the text would have before shrinking.
    const int targetPixelSize = std::max(1, int(std::round(m_outputHeight * style.maxSize)));
    m_font.setLetterSpacing(QFont::AbsoluteSpacing, targetPixelSize * style.letterSpacing);
}

bool LayoutTextMeasure::fits(const QString &text, double size) const
{
    QFont font = m_font;
    font.setPixelSize(std::max(1, int(std::round(m_outputHeight * size))));

    QTextLayout layout(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    layout.setTextOption(option);

    double height = 0;
    bool wordTooWide = false;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(m_area.width());
        wordTooWide = wordTooWide || line.naturalTextWidth() > m_area.width();
        height += line.height() * m_lineHeight;   // as Text's proportional lineHeight
    }
    layout.endLayout();
    return !wordTooWide && height <= m_area.height();
}

namespace {

struct MarkedText {
    QString text;
    QList<QTextLayout::FormatRange> formats;
};

// `styled` as QML's Text.StyledText reads it: runs of space become one space, and the tags that
// scripture's expansion writes (<font size>, <i>, <br>) become formats and line breaks. Colors take no
// room. `fullPixelSize` is the text's size before it shrinks: Text.Fit leaves <font size> text at its
// share of that, however small the text around it gets.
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

struct Drawn {
    bool fits;   // no line is too wide, and they all end inside the box
    bool cut;    // Text elides it
};

// How Text draws `text` in `area` with `font`. It elides when a second or later line ends below the box, or
// when the only line is too wide. One line that is too tall, or a long word among other lines, runs past
// the box but isn't cut.
Drawn draw(const MarkedText &text, const QFont &font, QSizeF area, double lineHeight)
{
    QTextLayout layout(text.text, font);
    layout.setFormats(text.formats);
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    option.setUseDesignMetrics(true);   // as Text does
    layout.setTextOption(option);

    double height = 0;
    double widest = 0;
    int lines = 0;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(area.width());
        height += line.height() * lineHeight;
        widest = std::max(widest, line.naturalTextWidth());
        if (++lines > 1 && height > area.height())
            return {false, true};
    }
    layout.endLayout();
    const bool tooWide = widest > area.width();
    return {!tooWide && height <= area.height(), lines == 1 && tooWide};
}

} // namespace

bool LayoutTextMeasure::cuts(const ContentRegion &region) const
{
    if (m_area.width() <= 0 || m_area.height() <= 0)
        return !region.text.isEmpty();
    const int full = std::max(1, int(std::round(m_outputHeight * region.style.maxSize)));
    // Text.Fit starts from the full size, so a smallest size above it has no effect.
    const int smallest = std::clamp(int(std::round(m_outputHeight * region.style.minSize)), 1, full);

    MarkedText marked;
    if (region.styled)
        marked = readStyled(region.text, full);
    else
        marked.text = QString(region.text).replace(QLatin1Char('\n'), QChar(QChar::LineSeparator));
    // Text draws no empty line after a break at the very end.
    if (marked.text.endsWith(QChar(QChar::LineSeparator)))
        marked.text.chop(1);

    QFont font = m_font;
    font.setFamily(region.style.fontFamily);   // Text takes "" as a family of its own, not as the app's font
    const auto drawnAt = [&](int pixelSize) {
        font.setPixelSize(pixelSize);
        return draw(marked, font, m_area, m_lineHeight);
    };
    if (!drawnAt(smallest).cut)
        return false;
    // Verse numbers don't shrink, so the lines can break better at a size above the smallest. Text.Fit tries
    // the full size and then halves the way down to the smallest, and it keeps a size that fits.
    double size = full;
    for (int tried = 0; int(size) > smallest; size = (smallest + size) / 2) {
        if (int(size) != tried && drawnAt(int(size)).fits)
            return false;
        tried = int(size);
    }
    return true;
}

bool textIsCut(const ContentRegion &region, QSize outputSize)
{
    return LayoutTextMeasure(region.style, outputSize).cuts(region);
}

} // namespace visualis

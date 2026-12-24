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

RegionLayout::RegionLayout(const RegionStyle &style, QSizeF outputSize)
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
    double lastLine = 0;
    double widest = 0;
    int lines = 0;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(m_area.width());
        lastLine = line.height();
        height += lastLine * m_lineHeight;   // as Text's proportional lineHeight
        widest = std::max(widest, line.naturalTextWidth());
        if (++lines > 1 && height > m_area.height())
            return {false, true};
    }
    layout.endLayout();
    // Text.Fit counts the last line's full height when lineHeight is below 1.
    if (asOutput && m_lineHeight < 1)
        height += lastLine * (1 - m_lineHeight);
    const bool tooWide = widest > m_area.width();
    return {!tooWide && height <= m_area.height(), lines == 1 && tooWide};
}

namespace {

// This is a <font size> tag's share of the size of the words around it, stored on a format.
constexpr int kShare = QTextFormat::UserProperty;

struct MarkedText {
    QString text;
    QList<QTextLayout::FormatRange> formats;

    // Returns the formats for words of `pixelSize`. The tagged text is sized in floats, as StyledText sizes
    // it. A float rounds 70% of 45 and 85 px up, and a double would round it down.
    QList<QTextLayout::FormatRange> formatsAt(int pixelSize) const
    {
        QList<QTextLayout::FormatRange> sized = formats;
        for (QTextLayout::FormatRange &range : sized) {
            if (range.format.hasProperty(kShare))
                range.format.setProperty(QTextFormat::FontPixelSize,
                                         qRound(float(pixelSize) * float(range.format.doubleProperty(kShare))));
        }
        return sized;
    }

    bool hasSizeTags() const
    {
        return std::ranges::any_of(formats, [](const QTextLayout::FormatRange &range) { return range.format.hasProperty(kShare); });
    }
};

// Parses `styled` the way QML's Text.StyledText does. A run of spaces becomes one space. The tags that
// scripture's expansion writes (<font size>, <i>, <br>) become formats and line breaks. Colors are skipped
// because they don't change the layout.
MarkedText readStyled(const QString &styled)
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
                format.setProperty(kShare, m.captured(3) == QLatin1String("1") ? 0.7 : 0.8);
            open << format;
        }
    }
    if (at < styled.size())
        write(QStringView(styled).mid(at));
    return out;
}

// This is one region's text, as the audience output lays it out.
class RegionText
{
public:
    RegionText(const ContentRegion &region, QSizeF outputSize)
        : m_layout(region.style, outputSize),
          m_full(m_layout.pixelSize(region.style.maxSize)),
          // Text.Fit starts from the full size, so a smallest size above the full size has no effect.
          m_smallest(std::min(m_layout.pixelSize(region.style.minSize), m_full))
    {
        m_layout.setFontFamily(region.style.fontFamily);   // Text takes "" as a family of its own, not as the app's font
        if (region.styled)
            m_marked = readStyled(region.text);
        else
            m_marked.text = QString(region.text).replace(QLatin1Char('\n'), QChar(QChar::LineSeparator));
        // Text doesn't draw an empty line after a break at the very end.
        if (m_marked.text.endsWith(QChar(QChar::LineSeparator)))
            m_marked.text.chop(1);
    }

    bool hasRoom() const { return !m_layout.area().isEmpty(); }
    bool hasSizeTags() const { return m_marked.hasSizeTags(); }
    int full() const { return m_full; }
    int smallest() const { return m_smallest; }
    RegionLayout::Drawn drawnAt(int pixelSize) const
    {
        return m_layout.draw(m_marked.text, pixelSize, m_marked.formatsAt(pixelSize), true);
    }

private:
    RegionLayout m_layout;
    int m_full;
    int m_smallest;
    MarkedText m_marked;
};

} // namespace

int fittedPixelSize(const ContentRegion &region, QSizeF outputSize)
{
    const RegionText text(region, outputSize);
    if (!text.hasSizeTags() || !text.hasRoom() || text.drawnAt(text.full()).fits)
        return text.full();
    int fits = text.smallest();   // or nothing does, and Text elides at this size
    int tooLarge = text.full();
    while (tooLarge - fits > 1) {
        const int size = (fits + tooLarge) / 2;
        (text.drawnAt(size).fits ? fits : tooLarge) = size;
    }
    return fits;
}

bool textIsCut(const ContentRegion &region, QSize outputSize)
{
    const RegionText text(region, outputSize);
    if (!text.hasRoom())
        return !region.text.isEmpty();
    // All of the text shrinks together, so text that is cut at the smallest size is cut at every size.
    return text.drawnAt(text.smallest()).cut;
}

} // namespace visualis

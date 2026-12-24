#include "output/regionlayout.h"

#include <QFontMetricsF>
#include <QHash>
#include <QRegularExpression>
#include <QTextCharFormat>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <functional>

namespace visualis {

QSize measuringSize(qreal aspect)
{
    return std::isfinite(aspect) && aspect > 0 ? QSize(qMax(1, qRound(1080 * aspect)), 1080) : QSize();
}

RegionLayout::RegionLayout(const RegionStyle &style, QSizeF outputSize)
    : m_lineHeight(style.lineHeight), m_outputHeight(outputSize.height()),
      m_alignment(Qt::Alignment(style.horizontalAlignment()) | Qt::Alignment(style.verticalAlignment()))
{
    const double width = outputSize.width() * style.frame.width();
    const double height = outputSize.height() * style.frame.height();
    // This is the box's padding, capped so that some of the frame is left. It matches padPx in
    // RegionBox.qml.
    m_padding = std::min(std::round(m_outputHeight * style.boxPadding()),
                         std::floor(std::max(0.0, std::min(width, height) - 2) / 2));
    m_area = QSizeF(width - 2 * m_padding, height - 2 * m_padding);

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

void RegionLayout::prepare(QTextLayout &layout, int pixelSize, const QList<QTextLayout::FormatRange> &formats,
                           bool asOutput) const
{
    QFont font = m_font;
    font.setPixelSize(pixelSize);
    layout.setFont(font);
    layout.setFormats(formats);
    QTextOption option;
    if (asOutput)
        option.setAlignment(m_alignment & Qt::AlignHorizontal_Mask);
    option.setWrapMode(QTextOption::WordWrap);
    option.setUseDesignMetrics(asOutput);
    layout.setTextOption(option);
}

RegionLayout::Drawn RegionLayout::draw(const QString &text, int pixelSize, const QList<QTextLayout::FormatRange> &formats,
                                       bool asOutput) const
{
    QTextLayout layout(text);
    prepare(layout, pixelSize, formats, asOutput);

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
            return {false, true, lines};
    }
    layout.endLayout();
    // Text.Fit counts the last line's full height when lineHeight is below 1.
    if (asOutput && m_lineHeight < 1)
        height += lastLine * (1 - m_lineHeight);
    const bool tooWide = widest > m_area.width();
    return {!tooWide && height <= m_area.height(), lines == 1 && tooWide, lines};
}

QList<QRectF> RegionLayout::lines(const QString &text, int startSize, int pixelSize,
                                  const QList<QTextLayout::FormatRange> &formats) const
{
    QTextLayout layout(text);
    prepare(layout, pixelSize, formats, true);

    QList<QRectF> lines;
    double height = 0;
    int from = 0;   // where the last line starts
    int length = 0;
    bool ellipsis = false;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(m_area.width());
        line.setPosition(QPointF(0, height));
        const double next = height + line.height() * m_lineHeight;
        if (!lines.isEmpty() && next > m_area.height()) {
            // Text leaves the ellipsis out when all the text from the last line on would fit on one line.
            // The breaks in it then keep the rest from showing. A zero-width space stands in for each.
            const QString rest = text.mid(from).replace(QChar(QChar::LineSeparator), QChar(0x200b));
            ellipsis = unwrappedLine(rest, from, pixelSize, formats).width() > m_area.width();
            break;
        }
        height = next;
        from = line.textStart();
        length = line.textLength();
        const QStringView words = QStringView(text).mid(from, length);
        QRectF rect = line.naturalTextRect();
        rect.setHeight(line.height());   // rounded up, as Text counts it
        // Text stretches each line but a paragraph's last.
        const bool stretched = m_alignment.testFlag(Qt::AlignJustify) && from + words.size() < text.size()
            && !words.endsWith(QChar(QChar::LineSeparator)) && words.trimmed().contains(QLatin1Char(' '));
        if (stretched)
            rect = QRectF(0, rect.y(), m_area.width(), rect.height());
        else if (words.trimmed().isEmpty())
            rect.setWidth(0);
        lines << rect;
    }
    layout.endLayout();
    if (lines.isEmpty())
        return lines;
    if (ellipsis || (lines.size() == 1 && lines.first().width() > m_area.width())) {
        const QRectF elided = elidedLine(text.mid(from, length), from, pixelSize, formats);
        lines.last().setLeft(elided.left());
        lines.last().setWidth(elided.width());
    }

    // Text places the lines in the box by their height less the space its line height adds below the last
    // one. It takes that space from the font at the size it starts from.
    QFont font = m_font;
    font.setPixelSize(startSize);
    const double spare = m_area.height() - height - int((1 - m_lineHeight) * std::ceil(QFontMetricsF(font).height()));
    const double top = m_alignment.testFlag(Qt::AlignBottom) ? spare : m_alignment.testFlag(Qt::AlignVCenter) ? spare / 2 : 0;
    for (QRectF &line : lines)
        line.translate(0, top);
    return lines;
}

QRectF RegionLayout::unwrappedLine(const QString &text, int from, int pixelSize,
                                   const QList<QTextLayout::FormatRange> &formats) const
{
    QList<QTextLayout::FormatRange> shifted;
    for (QTextLayout::FormatRange range : formats) {
        const int end = std::min(range.start + range.length - from, int(text.size()));
        range.start = std::max(0, range.start - from);
        range.length = end - range.start;
        if (range.length > 0)
            shifted << range;
    }
    QTextLayout layout(text);
    prepare(layout, pixelSize, shifted, true);
    QTextOption option = layout.textOption();
    option.setWrapMode(QTextOption::NoWrap);
    layout.setTextOption(option);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    line.setLineWidth(m_area.width());
    layout.endLayout();
    return line.naturalTextRect();
}

QRectF RegionLayout::elidedLine(const QString &line, int from, int pixelSize,
                                const QList<QTextLayout::FormatRange> &formats) const
{
    const auto shortened = [&](qsizetype kept) {
        return unwrappedLine(line.first(kept) + QChar(0x2026), from, pixelSize, formats);
    };
    qsizetype fits = 0;
    qsizetype tooMany = line.size();   // the ellipsis takes the place of at least one character
    while (tooMany - fits > 1) {
        const qsizetype kept = (fits + tooMany) / 2;
        (shortened(kept).width() <= m_area.width() ? fits : tooMany) = kept;
    }
    return shortened(fits);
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
        : m_layout(region.style, outputSize), m_grows(region.style.growToFit),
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
    int smallest() const { return m_smallest; }
    RegionLayout::Drawn drawnAt(int pixelSize) const
    {
        return m_layout.draw(m_marked.text, pixelSize, m_marked.formatsAt(pixelSize), true);
    }

    QList<QRectF> linesAt(int pixelSize) const
    {
        return m_layout.lines(m_marked.text, startSize(), pixelSize, m_marked.formatsAt(pixelSize));
    }
    // Returns the size for fittedPixelSize.
    int startSize() const
    {
        if (!hasRoom() || !(m_grows || m_marked.hasSizeTags()))
            return m_full;
        const RegionLayout::Drawn atFull = drawnAt(m_full);
        if (!atFull.fits) {
            // Text without size tags is left to Text.Fit. If no size fits, Text elides at the smallest.
            return m_marked.hasSizeTags() ? largestThat([](const RegionLayout::Drawn &d) { return d.fits; }, m_smallest, m_full)
                                          : m_full;
        }
        if (!m_grows || m_marked.text.trimmed().isEmpty())
            return m_full;
        return largestThat([&](const RegionLayout::Drawn &d) { return d.fits && d.lines <= atFull.lines; }, m_full,
                           std::max(m_full, int(std::ceil(m_layout.area().height()))) + 1);
    }

private:
    // Returns the largest size from `size` up to but not including `tooLarge` at which `suits` is true, or
    // `size` if there is none.
    int largestThat(const std::function<bool(const RegionLayout::Drawn &)> &suits, int size, int tooLarge) const
    {
        while (tooLarge - size > 1) {
            const int middle = (size + tooLarge) / 2;
            (suits(drawnAt(middle)) ? size : tooLarge) = middle;
        }
        return size;
    }

    RegionLayout m_layout;
    bool m_grows;
    int m_full;
    int m_smallest;
    MarkedText m_marked;
};

} // namespace

int fittedPixelSize(const ContentRegion &region, QSizeF outputSize)
{
    return RegionText(region, outputSize).startSize();
}

QList<QRectF> drawnLines(const ContentRegion &region, QSizeF outputSize, int pixelSize)
{
    const RegionText text(region, outputSize);
    return text.hasRoom() ? text.linesAt(pixelSize) : QList<QRectF>();
}

QList<QRectF> lineBars(const ContentRegion &region, QSizeF outputSize, int pixelSize)
{
    const RegionLayout box(region.style, outputSize);
    const double padding = box.padding();
    const QRectF edges(0, 0, box.area().width() + 2 * padding, box.area().height() + 2 * padding);
    QList<QRectF> bars;
    for (const QRectF &line : drawnLines(region, outputSize, pixelSize)) {
        if (line.width() > 0)
            bars << (QRectF(line.adjusted(0, 0, 2 * padding, 2 * padding).toAlignedRect()) & edges);
    }
    return bars;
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

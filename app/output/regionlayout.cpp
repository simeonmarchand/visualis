#include "output/regionlayout.h"

#include "output/lineplacement.h"

#include <QFontMetricsF>
#include <QHash>
#include <QRegularExpression>
#include <QTextCharFormat>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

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

QFont RegionLayout::font(int pixelSize) const
{
    QFont font = m_font;
    font.setPixelSize(pixelSize);
    return font;
}

void RegionLayout::prepare(QTextLayout &layout, int pixelSize, const QList<QTextLayout::FormatRange> &formats,
                           bool asOutput) const
{
    layout.setFont(font(pixelSize));
    layout.setFormats(formats);
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    option.setUseDesignMetrics(asOutput);
    layout.setTextOption(option);
}

RegionLayout::Drawn RegionLayout::draw(const QString &text, int pixelSize, const QList<QTextLayout::FormatRange> &formats,
                                       bool asOutput) const
{
    QTextLayout layout(text);
    prepare(layout, pixelSize, formats, asOutput);
    const QSizeF area = linesArea(pixelSize);

    double height = 0;
    double lastLine = 0;
    double widest = 0;
    int lines = 0;
    const bool allFit = layOutLines(layout, area, [&](const QTextLine &line, double bottom) {
        height = bottom;
        lastLine = line.height();
        widest = std::max(widest, line.naturalTextWidth());
        ++lines;
    });
    if (!allFit)
        return {false, true, lines};
    // Text.Fit counts the last line's full height when lineHeight is below 1.
    if (asOutput && m_lineHeight < 1)
        height += lastLine * (1 - m_lineHeight);
    const bool tooWide = widest > area.width();
    return {!tooWide && height <= area.height(), lines == 1 && tooWide, lines};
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
          m_alignment(Qt::Alignment(region.style.horizontalAlignment()) | Qt::Alignment(region.style.verticalAlignment())),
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
        if (region.style.isList() && !region.styled) {
            m_markers = listMarkers(region.style.list, m_marked.text);
            m_layout.setMarkers(m_markers);
        }
    }

    QSizeF area() const { return m_layout.area(); }
    bool hasRoom() const { return !area().isEmpty(); }
    int smallest() const { return m_smallest; }
    RegionLayout::Drawn drawnAt(int pixelSize) const
    {
        return m_layout.draw(m_marked.text, pixelSize, m_marked.formatsAt(pixelSize), true);
    }

    int indentAt(int startSize) const { return m_layout.indent(startSize); }
    QList<PlacedLine> linesAt(int startSize, int pixelSize) const
    {
        return hasRoom() ? placedLines(m_layout, m_alignment, m_marked.text, m_marked.formatsAt(pixelSize), startSize, pixelSize)
                         : QList<PlacedLine>();
    }
    // Returns the marker of `line`, or nullopt if it has none: it is empty, or it continues a wrapped line.
    std::optional<PlacedMarker> markerOf(const PlacedLine &line, int startSize, int pixelSize) const
    {
        const auto marker = std::ranges::lower_bound(m_markers, line.start, {}, &ListMarker::at);
        if (marker == m_markers.cend() || marker->at >= line.start + line.length)
            return std::nullopt;
        const double width = QFontMetricsF(markerFont(m_layout.font(pixelSize))).horizontalAdvance(marker->text);
        return PlacedMarker{marker->text, line.firstWord - markerGap(startSize) - width, line.baseline};
    }
    // Returns the size at which text that doesn't grow starts, for fittedPixelSize.
    int startSize() const
    {
        // Text.Fit shrinks text without size tags, but not a list's indent.
        return m_marked.hasSizeTags() || !m_markers.isEmpty() ? largestThatFits(m_full) : m_full;
    }
    // Returns the largest size up to `size` at which the text fits, or the smallest size if none does.
    int largestThatFits(int size) const
    {
        if (!hasRoom() || drawnAt(size).fits)
            return size;
        return largestThat([](const RegionLayout::Drawn &d) { return d.fits; }, std::min(m_smallest, size), size);
    }
    // Returns the largest size at which the text fits in no more lines than at the full size. Returns nullopt
    // if it doesn't fit at the full size.
    std::optional<int> grownSize() const
    {
        const RegionLayout::Drawn atFull = drawnAt(m_full);
        if (!hasRoom() || !atFull.fits)
            return std::nullopt;
        if (m_marked.text.trimmed().isEmpty())
            return m_full;
        return largestThat([&](const RegionLayout::Drawn &d) { return d.fits && d.lines <= atFull.lines; }, m_full,
                           std::max(m_full, int(std::ceil(area().height()))) + 1);
    }

private:
    // Returns the largest size at which `suits` is true, starting at `size` and stopping before `tooLarge`.
    // Returns `size` if there is none.
    int largestThat(const std::function<bool(const RegionLayout::Drawn &)> &suits, int size, int tooLarge) const
    {
        while (tooLarge - size > 1) {
            const int middle = (size + tooLarge) / 2;
            (suits(drawnAt(middle)) ? size : tooLarge) = middle;
        }
        return size;
    }

    RegionLayout m_layout;
    Qt::Alignment m_alignment;
    int m_full;
    int m_smallest;
    MarkedText m_marked;
    QList<ListMarker> m_markers;   // empty for text that isn't a list
};

} // namespace

int fittedPixelSize(const ContentRegion &region, QSizeF viewSize, qreal outputAspect)
{
    const RegionText text(region, viewSize);
    if (region.style.growToFit) {
        const QSize measured = measuringSize(outputAspect);
        if (measured.isEmpty())
            return text.startSize();
        if (const std::optional<int> grown = RegionText(region, measured).grownSize())
            return text.largestThatFits(std::max(1, int(*grown * viewSize.height() / measured.height())));
    }
    return text.startSize();
}

int fittedPixelSize(const ContentRegion &region, QSizeF outputSize)
{
    return fittedPixelSize(region, outputSize, outputSize.width() / outputSize.height());
}

QList<QRectF> drawnLines(const ContentRegion &region, QSizeF outputSize, int startSize, int pixelSize)
{
    QList<QRectF> lines;
    for (const PlacedLine &line : RegionText(region, outputSize).linesAt(startSize, pixelSize))
        lines << line.rect;
    return lines;
}

int listIndent(const ContentRegion &region, QSizeF outputSize, int startSize)
{
    return RegionText(region, outputSize).indentAt(startSize);
}

QList<PlacedMarker> drawnMarkers(const ContentRegion &region, QSizeF outputSize, int startSize, int pixelSize)
{
    const RegionText text(region, outputSize);
    QList<PlacedMarker> markers;
    for (const PlacedLine &line : text.linesAt(startSize, pixelSize)) {
        if (const std::optional<PlacedMarker> marker = text.markerOf(line, startSize, pixelSize))
            markers << *marker;
    }
    return markers;
}

QList<QRectF> lineBars(const ContentRegion &region, QSizeF outputSize, int startSize, int pixelSize)
{
    const RegionText text(region, outputSize);
    const QSizeF box(outputSize.width() * region.style.frame.width(), outputSize.height() * region.style.frame.height());
    const double padding = (box.width() - text.area().width()) / 2;
    // The whole pixels inside the box. The allowance is for a width such as 959.9999.
    const QRect inside(0, 0, int(box.width() + 0.01), int(box.height() + 0.01));
    QList<QRectF> bars;
    for (const PlacedLine &line : text.linesAt(startSize, pixelSize)) {
        if (line.rect.width() <= 0)
            continue;
        QRectF bar = line.rect;
        if (const std::optional<PlacedMarker> marker = text.markerOf(line, startSize, pixelSize))
            bar.setLeft(std::min(bar.left(), marker->x));
        bars << QRectF(bar.adjusted(0, 0, 2 * padding, 2 * padding).toAlignedRect() & inside);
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

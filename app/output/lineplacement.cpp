#include "output/lineplacement.h"

#include "output/regionlayout.h"

#include <QFontMetricsF>
#include <QTextOption>

#include <algorithm>
#include <cmath>

namespace visualis {

namespace {

// Places a single line of text on its own, without wrapping it.
class UnwrappedLine
{
public:
    // The line starts at `from` in the text that `formats` are for.
    UnwrappedLine(const RegionLayout &box, Qt::Alignment alignment, int pixelSize,
                  const QList<QTextLayout::FormatRange> &formats, int from)
        : m_box(box), m_alignment(alignment), m_pixelSize(pixelSize), m_formats(formats), m_from(from)
    {
    }

    QRectF placed(const QString &text) const
    {
        QList<QTextLayout::FormatRange> shifted;
        for (QTextLayout::FormatRange range : m_formats) {
            const int end = std::min(range.start + range.length - m_from, int(text.size()));
            range.start = std::max(0, range.start - m_from);
            range.length = end - range.start;
            if (range.length > 0)
                shifted << range;
        }
        QTextLayout layout(text);
        m_box.prepare(layout, m_pixelSize, shifted, true);
        QTextOption option = layout.textOption();
        option.setAlignment(m_alignment);
        option.setWrapMode(QTextOption::NoWrap);
        layout.setTextOption(option);
        layout.beginLayout();
        QTextLine line = layout.createLine();
        line.setLineWidth(m_box.area().width());
        layout.endLayout();
        return line.naturalTextRect();
    }

    // Returns the place of `line` after an ellipsis replaces as much of its end as needed.
    QRectF elided(const QString &line) const
    {
        const auto shortened = [&](qsizetype kept) { return placed(line.first(kept) + QChar(0x2026)); };
        qsizetype fits = 0;
        qsizetype tooMany = line.size();   // the ellipsis takes the place of at least one character
        while (tooMany - fits > 1) {
            const qsizetype kept = (fits + tooMany) / 2;
            (shortened(kept).width() <= m_box.area().width() ? fits : tooMany) = kept;
        }
        return shortened(fits);
    }

private:
    const RegionLayout &m_box;
    Qt::Alignment m_alignment;
    int m_pixelSize;
    const QList<QTextLayout::FormatRange> &m_formats;
    int m_from;
};

} // namespace

QList<QRectF> placedLines(const RegionLayout &box, Qt::Alignment alignment, const QString &text,
                          const QList<QTextLayout::FormatRange> &formats, int startSize, int pixelSize)
{
    const Qt::Alignment across = alignment & Qt::AlignHorizontal_Mask;
    const QSizeF area = box.area();
    QTextLayout layout(text);
    box.prepare(layout, pixelSize, formats, true);
    QTextOption option = layout.textOption();
    option.setAlignment(across);
    layout.setTextOption(option);

    QList<QRectF> lines;
    double height = 0;
    int from = 0;   // where the last line starts
    int length = 0;
    const bool allFit = box.layOutLines(layout, [&](const QTextLine &line, double bottom) {
        height = bottom;
        from = line.textStart();
        length = line.textLength();
        const QStringView words = QStringView(text).mid(from, length);
        QRectF rect = line.naturalTextRect();
        rect.setHeight(line.height());   // rounded up, as Text counts it
        // Text stretches every line except the last one in a paragraph.
        const bool stretched = across.testFlag(Qt::AlignJustify) && from + length < text.size()
            && !words.endsWith(QChar(QChar::LineSeparator)) && words.trimmed().contains(QLatin1Char(' '));
        if (stretched)
            rect = QRectF(0, rect.y(), area.width(), rect.height());
        else if (words.trimmed().isEmpty())
            rect.setWidth(0);
        lines << rect;
    });
    if (lines.isEmpty())
        return lines;

    // Text ends the last line of cut text with an ellipsis. It omits the ellipsis on an empty line, and
    // when all the text from that line on would fit on one line. In that case the line breaks in the text
    // hide the rest of it. To measure that text on one line, a zero-width space stands in for each break.
    const UnwrappedLine last(box, across, pixelSize, formats, from);
    const QString rest = text.mid(from).replace(QChar(QChar::LineSeparator), QChar(0x200b));
    const bool cut = !allFit || (lines.size() == 1 && lines.first().width() > area.width());
    if (cut && lines.last().width() > 0 && last.placed(rest).width() > area.width()) {
        const QRectF elided = last.elided(text.mid(from, length));
        lines.last().setLeft(elided.left());
        lines.last().setWidth(elided.width());
    }

    // Text places the lines in the box by their height, minus the space that its line height adds below the
    // last line. It calculates that space from the font at the starting size.
    const double spare = area.height() - height
        - int((1 - box.lineHeight()) * std::ceil(QFontMetricsF(box.font(startSize)).height()));
    const double top = alignment.testFlag(Qt::AlignBottom) ? spare : alignment.testFlag(Qt::AlignVCenter) ? spare / 2 : 0;
    for (QRectF &line : lines)
        line.translate(0, top);
    return lines;
}

} // namespace visualis

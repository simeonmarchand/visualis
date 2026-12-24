#pragma once

#include "live/liveitem.h"
#include "template/template.h"

#include <QFont>
#include <QList>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QTextLayout>

namespace visualis {

// Returns the size at which to measure the audience output's text, for the output's shape. The size is
// empty when `aspect` isn't a shape. It is always 1080 lines high, so the result is approximate. Font sizes
// are whole pixels, so text that only just fits here may not fit on a display of another height, and the
// reverse.
QSize measuringSize(qreal aspect);

// Lays text out where the audience output puts a region (AudienceLyrics.qml). The text wraps by word in the
// frame less the box's padding, with the style's font, letter spacing and line height.
class RegionLayout
{
public:
    struct Drawn {
        bool fits;   // no line is too wide, and they all end inside the box
        // True when QML's Text elides the text. Text does that when a second or later line ends below the
        // box, or when the only line is too wide. A single line that is too tall extends past the box but
        // isn't cut. The same is true of a long word among other lines.
        bool cut;
        int lines;   // how many were laid out before the text ran out of room
    };

    RegionLayout(const RegionStyle &style, QSizeF outputSize);

    QSizeF area() const { return m_area; }
    double padding() const { return m_padding; }
    // Converts a fraction of the output's height to a font size. Fonts take only whole pixels.
    int pixelSize(double size) const;
    void setFontFamily(const QString &family) { m_font.setFamily(family); }
    // `asOutput` spaces the letters by the font's design metrics and measures the last line as Text does.
    // The splitter doesn't use it, so readings keep their current breaks.
    Drawn draw(const QString &text, int pixelSize, const QList<QTextLayout::FormatRange> &formats = {},
               bool asOutput = false) const;
    // Returns a rect for each line that Text draws, as drawnLines does. `startSize` is the size Text starts
    // from, before Text.Fit shrinks it to `pixelSize`.
    QList<QRectF> lines(const QString &text, int startSize, int pixelSize,
                        const QList<QTextLayout::FormatRange> &formats) const;

private:
    // Readies `layout`, which holds the text, for its lines to be laid out.
    void prepare(QTextLayout &layout, int pixelSize, const QList<QTextLayout::FormatRange> &formats, bool asOutput) const;
    // Returns where `text`, which starts at `from` in the region's text, goes when it can't wrap.
    QRectF unwrappedLine(const QString &text, int from, int pixelSize, const QList<QTextLayout::FormatRange> &formats) const;
    // Returns the last line of cut text, which starts at `from` in the text, with its end replaced by an
    // ellipsis as Text does.
    QRectF elidedLine(const QString &line, int from, int pixelSize, const QList<QTextLayout::FormatRange> &formats) const;

    QFont m_font;        // everything but the size
    QSizeF m_area;       // where text goes, in pixels
    double m_padding;    // around that area, in pixels
    double m_lineHeight;
    double m_outputHeight;
    Qt::Alignment m_alignment;
};

// Returns the size at which AudienceLyrics starts `region`'s text. Text without <font size> tags starts at
// the style's largest size, and Text.Fit shrinks it. Text with those tags starts at the largest whole size
// at which it fits, between the style's largest and smallest sizes. The tags keep their share of each size.
// If the text fits at none of these sizes, it starts at the smallest.
//
// With growToFit, text that fits at the style's largest size starts at the largest whole size at which it
// still fits in no more lines (#402). So growing never adds a line break.
int fittedPixelSize(const ContentRegion &region, QSizeF outputSize);

// Returns where the audience output draws each line of `region`'s text when the words are `pixelSize`
// pixels, measured from the top left of the area inside the box's padding. A line's height is its font's,
// without the style's line height. A line with nothing to see has no width.
QList<QRectF> drawnLines(const ContentRegion &region, QSizeF outputSize, int pixelSize);

// Returns a bar for each line that has something to see, for a fill behind the lines (#402). Each is as
// wide and as high as its line plus the box's padding on every side, in whole pixels from the box's top
// left. None goes past the box's edges.
QList<QRectF> lineBars(const ContentRegion &region, QSizeF outputSize, int pixelSize);

// Returns whether the audience output cuts off the end of `region`'s text. This is C++ because laying out
// one long slide in a hidden AudienceLyrics takes up to 70 ms (#583). tst_regionlayout compares the answer
// with the real AudienceLyrics.
bool textIsCut(const ContentRegion &region, QSize outputSize);

} // namespace visualis

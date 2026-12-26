#pragma once

#include "live/liveitem.h"
#include "output/textlist.h"
#include "template/template.h"

#include <QFont>
#include <QList>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QTextLayout>

#include <functional>

namespace visualis {

// Returns the size at which to measure the audience output's text, for the output's shape. The size is
// empty when `aspect` isn't a shape. It is always 1080 lines high, so the result is approximate. Font sizes
// are whole pixels, so text that only just fits here may not fit on a display of another height, and the
// reverse.
QSize measuringSize(qreal aspect);
// Returns the size to measure a slide's text at when its template has `shape` (#603). `outputSize` is the
// output's measuringSize, which a template with no shape fills.
QSize measuringSize(const TemplateShape &shape, QSize outputSize);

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
        int lines;   // how many lines there are, or how many come before the cut
    };

    RegionLayout(const RegionStyle &style, QSizeF outputSize);
    // Returns the layout with the font that QML's Text uses. Text treats "" as a family name, not as the app's font.
    static RegionLayout asText(const RegionStyle &style, QSizeF outputSize);

    QSizeF area() const { return m_area; }
    // Sets the markers of a list's text (#600). The splitter never sets them, so a reading keeps its breaks.
    void setMarkers(const QList<ListMarker> &markers) { m_markers = markers; }
    const QList<ListMarker> &markers() const { return m_markers; }
    // Returns a list's indent for words of `pixelSize`, or 0 for text that isn't a list.
    int indent(int pixelSize) const { return m_markers.isEmpty() ? 0 : listIndent(m_markers, font(pixelSize), m_area.width()); }
    // Returns the area that the lines get beside the indent. For text that isn't a list, this is area().
    QSizeF linesArea(int pixelSize) const { return m_area - QSizeF(indent(pixelSize), 0); }
    double lineHeight() const { return m_lineHeight; }   // a multiple of the font's
    QFont font(int pixelSize) const;
    // Converts a fraction of the output's height to a font size. Fonts take only whole pixels.
    int pixelSize(double size) const;
    // `asOutput` spaces the letters by the font's design metrics and measures the last line as Text does.
    // The splitter doesn't use it, so readings keep their current breaks.
    Drawn draw(const QString &text, int pixelSize, const QList<QTextLayout::FormatRange> &formats = {},
               bool asOutput = false) const;
    // Prepares `layout`, which holds the text, so that its lines can be laid out as draw() does.
    void prepare(QTextLayout &layout, int pixelSize, const QList<QTextLayout::FormatRange> &formats, bool asOutput) const;
    // Lays out the lines of a prepared `layout` in `area` from the top down. Calls `visit(line, bottom)` for each line,
    // where `bottom` is the height of the text up to the end of that line. Stops and returns false at a second
    // or later line that ends below the box, which is where Text starts to cut.
    template <typename Visit>
    bool layOutLines(QTextLayout &layout, QSizeF area, Visit visit) const
    {
        double bottom = 0;
        bool first = true;
        bool allFit = true;
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(area.width());
            line.setPosition(QPointF(0, bottom));
            bottom += line.height() * m_lineHeight;   // as Text's proportional lineHeight
            if (!first && bottom > area.height()) {
                allFit = false;
                break;
            }
            first = false;
            visit(line, bottom);
        }
        layout.endLayout();
        return allFit;
    }

private:
    QFont m_font;        // everything but the size
    QSizeF m_area;       // where text goes, in pixels
    double m_lineHeight;
    double m_outputHeight;
    QList<ListMarker> m_markers;
};

// Returns the largest size at which `suits` is true, starting at `size` and stopping before `tooLarge`. Returns `size` if
// `suits` is true at none of them.
int largestThat(const std::function<bool(int pixelSize)> &suits, int size, int tooLarge);

// Returns the size at which AudienceLyrics starts `region`'s text. Text without <font size> tags starts at
// the style's largest size, and Text.Fit shrinks it. Text with those tags starts at the largest whole size
// at which it fits, between the style's largest and smallest sizes. The tags keep their share of each size.
// If the text fits at none of these sizes, it starts at the smallest. A list also starts at the size that fits,
// because its indent depends on the size, and Text.Fit can't change the indent (#600).
//
// With growToFit, text that fits at the style's largest size starts at the largest whole size at which it
// still fits in no more lines (#402). Growing therefore never adds a line break. That size is found at
// measuringSize(outputAspect) and scaled to `viewSize`, rounded down. On a small preview, the rounded text
// size could otherwise give another number of lines, and with it a much larger or smaller size than on the
// output. `outputAspect` is the width / height of the output that the view stands for, because a preview's own
// shape can differ from it.
int fittedPixelSize(const ContentRegion &region, QSizeF viewSize, qreal outputAspect);
// Returns the size for an output, or for a view of exactly its shape.
int fittedPixelSize(const ContentRegion &region, QSizeF outputSize);

// Returns the indent in pixels of a list's words that start at `startSize`, which is fittedPixelSize (#600).
// Returns 0 for text that isn't a list. Styled text, such as a passage, is never a list, whatever its style says.
int drawnIndent(const ContentRegion &region, QSizeF outputSize, int startSize);

// Returns the markers that the audience output draws for a list's lines, from the top down. `startSize` and
// `pixelSize` mean the same as in drawnLines.
QList<PlacedMarker> drawnMarkers(const ContentRegion &region, QSizeF outputSize, int startSize, int pixelSize);

// Returns where the audience output draws each line of `region`'s text, as placedLines does. Text.Fit started
// at `startSize`, which is fittedPixelSize, and drew the words at `pixelSize`.
QList<QRectF> drawnLines(const ContentRegion &region, QSizeF outputSize, int startSize, int pixelSize);

// Returns a bar for each line that has something to see, for a fill behind the lines (#402). Each bar is the
// size of its line plus the box's padding on every side, in whole pixels from the box's top left. A list's bar
// also covers the line's marker (#600). No bar extends past the box's edges.
QList<QRectF> lineBars(const ContentRegion &region, QSizeF outputSize, int startSize, int pixelSize);

// Returns whether the audience output cuts off the end of `region`'s text. This is C++ because laying out
// one long slide in a hidden AudienceLyrics takes up to 70 ms (#583). tst_regionlayout compares the answer
// with the real AudienceLyrics.
bool textIsCut(const ContentRegion &region, QSize outputSize);

} // namespace visualis

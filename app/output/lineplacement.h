#pragma once

#include "output/textlist.h"

#include <QList>
#include <QRectF>
#include <QString>
#include <QTextLayout>

#include <optional>

namespace visualis {

class RegionLayout;

// A line of text as QML's Text draws it. The places are in pixels from the top left of the box's area.
struct PlacedLine {
    QRectF rect;   // the line's height is its font's height, without the style's line height
    // The marker right before the line's first word. A line that isn't in a list, that has nothing to see, or that
    // continues a wrapped line has none.
    std::optional<PlacedMarker> marker;
};

// Returns where QML's Text draws each line of `text` in the area of `box`, for a fill behind the lines (#402) and
// for a list's markers (#600). A list's lines are to the right of its indent. Text.Fit started at `startSize`
// and drew the words at `pixelSize`. A line with nothing to see has no width.
//
// This uses the same rules as Text for cut and justified lines, and tst_regionlayout compares it with the real
// Text. Text's lineLaidOut signal reports its lines, but connecting the signal changes how Text places them.
// The words move at any line height except 1. At 1.1, centered text moves about 17
// pixels on a 1080-line output.
QList<PlacedLine> placedLines(const RegionLayout &box, Qt::Alignment alignment, const QString &text,
                              const QList<QTextLayout::FormatRange> &formats, int startSize, int pixelSize);

} // namespace visualis

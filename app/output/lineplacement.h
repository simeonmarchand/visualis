#pragma once

#include <QList>
#include <QRectF>
#include <QString>
#include <QTextLayout>

namespace visualis {

class RegionLayout;

// Returns where QML's Text draws each line of `text` in the area of `box`, in pixels from the area's top left,
// for a fill behind the lines (#402). Text.Fit started at `startSize` and drew the words at `pixelSize`. A
// line's height is its font's height, without the style's line height. A line with nothing to see has no width.
//
// This uses the same rules as Text for cut and justified lines, and tst_regionlayout compares it with the real
// Text. Text's lineLaidOut signal reports its lines, but connecting the signal changes how Text places them.
// The words move at any line height except 1. At 1.1, centered text moves about 17
// pixels on a 1080-line output.
QList<QRectF> placedLines(const RegionLayout &box, Qt::Alignment alignment, const QString &text,
                          const QList<QTextLayout::FormatRange> &formats, int startSize, int pixelSize);

} // namespace visualis

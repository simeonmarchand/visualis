#pragma once

#include <QList>
#include <QRectF>
#include <QString>
#include <QTextLayout>

namespace visualis {

class RegionLayout;

// Returns where QML's Text draws each line of `text` in the area of `box`, in pixels from the area's top left,
// for a fill behind the lines (#402). Text.Fit started at `startSize` and drew the words at `pixelSize`. A
// line's height is its font's, without the style's line height. A line with nothing to see has no width.
//
// This follows Text's own rules for cut and justified lines, and tst_regionlayout compares it with the real
// Text. Text's lineLaidOut signal reports its lines, but connecting the signal changes how Text places them:
// at any line height but 1 the words move, by about 17 pixels on a 1080-line output at a line height of 1.1.
QList<QRectF> placedLines(const RegionLayout &box, Qt::Alignment alignment, const QString &text,
                          const QList<QTextLayout::FormatRange> &formats, int startSize, int pixelSize);

} // namespace visualis

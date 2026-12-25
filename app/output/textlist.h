#pragma once

#include "template/template.h"

#include <QFont>
#include <QList>
#include <QString>

namespace visualis {

// Works out the markers of a text box that is a list (#600). QML's plain Text has no hanging indent, so every
// line of the box is indented by the same amount, and the markers are drawn beside the text, in that indent.

struct ListMarker {
    int at = 0;     // the index in the text of the first visible character of the marker's line
    QString text;   // "•" or "12."
};

// Returns a marker for each line of `text` that has something to see. Only a line break starts a line here,
// not a wrap. An empty line doesn't use up a number.
QList<ListMarker> listMarkers(TextList list, const QString &text);

// Returns the font of the markers, for words in `words`. A marker has no underline or strikeout. The space
// between letters doesn't apply to it, so its right edge is the end of its last letter.
QFont markerFont(QFont words);

// Returns the space in pixels between a marker and its line's first word.
double markerGap(int pixelSize);

// Returns the indent in whole pixels: the widest of `markers` plus the gap, but at most half of `width`. Every
// marker counts, even one on a line that is cut off, so that the indent doesn't depend on what fits.
int listIndent(const QList<ListMarker> &markers, const QFont &words, double width);

} // namespace visualis

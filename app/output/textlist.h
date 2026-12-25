#pragma once

#include "template/template.h"

#include <QFont>
#include <QList>
#include <QPointF>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace visualis {

// Works out the markers of a text box that is a list (#600). QML's plain Text has no hanging indent, so every
// line of the box is indented by the same amount, and the markers are drawn beside the text, in that indent.

struct ListMarker {
    int at = 0;     // the index in the text of the first visible character of the marker's line
    QString text;   // "•" or "12."

    bool operator==(const ListMarker &) const = default;
};

// A marker as it's drawn. `x` is its left edge. Both numbers are in pixels, from the top left of the area that
// the text and the indent share.
struct PlacedMarker
{
    Q_GADGET
    QML_VALUE_TYPE(placedMarker)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(double x MEMBER x)
    Q_PROPERTY(double baseline MEMBER baseline)

public:
    QString text;
    double x = 0;
    double baseline = 0;
};

// Returns a marker for each line of `text` that has something to see. Only a line break starts a line here,
// not a wrap. An empty line doesn't use up a number.
QList<ListMarker> listMarkers(TextList list, const QString &text);

// Returns how far the left edge of `marker` is from its line's first word, for words in the font `words`. This is
// the marker's width and the gap after it. A marker has no underline or strikeout. The space between letters
// doesn't apply to it, so the gap starts at the end of its last letter.
double markerLead(const ListMarker &marker, const QFont &words);

// Returns the indent in whole pixels: the largest markerLead of `markers`, but at most half of `width`. Every
// marker counts, even one on a line that is cut off, so that the indent doesn't depend on what fits.
int listIndent(const QList<ListMarker> &markers, const QFont &words, double width);

// A marker of text that is being typed. QML knows where the TextEdit draws the word at `at`.
struct TypedMarker
{
    Q_GADGET
    QML_VALUE_TYPE(typedMarker)
    Q_PROPERTY(int at READ at)

public:
    int at() const { return marker.at; }
    // Returns the marker placed before its line's first word. `word` is that word's left edge and baseline.
    Q_INVOKABLE visualis::PlacedMarker placedBefore(QPointF word) const { return {marker.text, word.x() - lead, word.y()}; }

    ListMarker marker;
    double lead = 0;

    bool operator==(const TypedMarker &) const = default;
};

struct TypedList
{
    Q_GADGET
    QML_VALUE_TYPE(typedList)
    Q_PROPERTY(int indent MEMBER indent)
    Q_PROPERTY(QList<visualis::TypedMarker> markers MEMBER markers)

public:
    int indent = 0;
    QList<TypedMarker> markers;
};

// Returns the indent and the markers of a list whose `text` is being typed in `font`, in an area `width` wide. Text
// with nothing to see has the indent of one marker, so the caret doesn't move when the first marker appears.
TypedList typedList(TextList list, const QString &text, const QFont &font, double width);

} // namespace visualis

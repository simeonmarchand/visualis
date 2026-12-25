#pragma once

#include "live/liveitem.h"

#include <QSizeF>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace visualis {

// Works out the one line of text that moves through a scrolling box (#599).

struct ScrollLine
{
    Q_GADGET
    QML_VALUE_TYPE(scrollLine)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(int pixelSize MEMBER pixelSize)
    Q_PROPERTY(bool toRight MEMBER toRight)

public:
    QString text;
    int pixelSize = 1;
    bool toRight = false;   // it moves from left to right

    bool operator==(const ScrollLine &) const = default;
};

// Whether the outputs scroll `region`'s text. Styled text, such as a passage, never scrolls, whatever its style says.
bool textScrolls(const ContentRegion &region);

// Returns the line for a region that scrolls, in a view of `viewSize`. It holds every typed line that has visible
// text, with a gap between them. It has the style's largest size, or the largest whole size at which one line fits
// the height of the box inside its padding. The style's smallest size doesn't limit it.
ScrollLine scrollLine(const ContentRegion &region, QSizeF viewSize);

// Returns how long the line takes to come in at one side of the box, cross it and leave completely, in milliseconds.
// Returns 0 for a region that doesn't scroll. `outputSize` is measuringSize().
double scrollPassMs(const ContentRegion &region, QSizeF outputSize);

} // namespace visualis

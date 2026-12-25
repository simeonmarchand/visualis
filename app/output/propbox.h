#pragma once

#include "live/liveitem.h"
#include "live/propstate.h"

#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QtQml/qqmlregistration.h>

namespace visualis {

// Where props go on an output whose width / height is `outputAspect`. Sizes and frames are fractions
// of the output's width and height. The margin is 3 % of its shorter side, the same on every edge.

// The most room a prop can have.
QSizeF propSpace(double outputAspect);
// The frame of a box of this size. A box that is larger than propSpace shrinks to it.
QRectF propFrame(PropPlace place, QSizeF box, double outputAspect);
// The frame of a picture `size` wide and of this width / height. A picture too large for the output
// is as large as fits, in its own shape. Empty while the picture's shape isn't known.
QRectF propPictureFrame(PropPlace place, double size, double pictureAspect, double outputAspect);

} // namespace visualis

// Where a prop (#376) goes on an output of a given width / height, and how its words look, for PropView.
class PropBox : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // A text prop as one region, which AudienceLyrics draws as it draws a slide's text. The region is the
    // size of the words, so a fill behind them fits them. Words too long for the output shrink to fit it.
    // They have the built-in Lyrics template's font and shadow.
    Q_INVOKABLE static visualis::Content words(const visualis::LiveProp &live, qreal outputAspect);
    // visualis::propPictureFrame for the prop, from its picture's size in any unit.
    Q_INVOKABLE static QRectF pictureFrame(const visualis::LiveProp &live, QSizeF picture, qreal outputAspect);
};

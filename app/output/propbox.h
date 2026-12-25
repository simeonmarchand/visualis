#pragma once

#include "live/liveitem.h"
#include "live/propstate.h"

#include <QObject>
#include <QRectF>
#include <QtQml/qqmlregistration.h>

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

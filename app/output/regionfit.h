#pragma once

#include "template/template.h"

#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QtQml/qqmlregistration.h>

// Gives AudienceLyrics the size at which to start StyledText. Text.Fit can't shrink the text in <font size>
// tags, such as verse numbers and small capitals. Qt sizes that text once, from the size at which Text.Fit
// starts (#592).
class RegionFit : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Returns fittedPixelSize for StyledText `text`. `frame` replaces the style's own frame.
    Q_INVOKABLE static int pixelSize(const QString &text, const visualis::RegionStyle &style, const QRectF &frame,
                                     QSizeF outputSize);
};

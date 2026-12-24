#pragma once

#include "template/template.h"

#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QtQml/qqmlregistration.h>

// Gives AudienceLyrics the size at which to start StyledText. Text.Fit can't shrink <font size> tags (verse
// numbers, small capitals), because Qt sizes them once, from the size that Fit starts at (#592).
class RegionFit : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Returns fittedPixelSize for StyledText `text` in `frame`, which replaces the style's own.
    Q_INVOKABLE static int pixelSize(const QString &text, const visualis::RegionStyle &style, const QRectF &frame,
                                     QSizeF outputSize);
};

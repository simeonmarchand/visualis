#pragma once

#include "template/template.h"

#include <QList>
#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QtQml/qqmlregistration.h>

// Gives AudienceLyrics what QML can't work out from its Text: where each line is, for a fill behind the lines
// (#402), and the size at which to start StyledText. Text.Fit can't shrink the text in <font size>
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
    // Returns lineBars for text that the output draws at `pixelSize`. `frame` replaces the style's own frame.
    Q_INVOKABLE static QList<QRectF> lineBars(const QString &text, const visualis::RegionStyle &style, bool styled,
                                              const QRectF &frame, QSizeF outputSize, int pixelSize);
};

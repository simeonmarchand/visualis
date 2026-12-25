#pragma once

#include "output/regionlayout.h"
#include "template/template.h"

#include <QFont>
#include <QList>
#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Calculates the line places and starting sizes that AudienceLyrics can't get from its Text. A fill behind the
// lines needs the place of each line (#402). lineplacement.h explains why Text's own signal can't provide it.
// Text.Fit only shrinks text, so text that grows starts at the size that fills its box. Text.Fit also can't
// shrink the text in <font size> tags, such as verse numbers and small capitals. Qt sizes that text once, from
// the size at which Text.Fit starts (#592).
class RegionFit : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Returns fittedPixelSize for `text` in a view of `viewSize`. `frame` replaces the style's own frame.
    Q_INVOKABLE static int pixelSize(const QString &text, const visualis::RegionStyle &style, bool styled,
                                     const QRectF &frame, QSizeF viewSize, qreal outputAspect);
    // Returns lineBars for text that starts at `startSize` and that the output draws at `pixelSize`. `frame`
    // replaces the style's own frame.
    Q_INVOKABLE static QList<QRectF> lineBars(const QString &text, const visualis::RegionStyle &style, bool styled,
                                              const QRectF &frame, QSizeF outputSize, int startSize, int pixelSize);
    // Returns listIndent for a list's plain text that starts at `startSize` (#600).
    Q_INVOKABLE static int listIndent(const QString &text, const visualis::RegionStyle &style, const QRectF &frame,
                                      QSizeF outputSize, int startSize);
    // Returns drawnMarkers for a list's plain text. The sizes are as for lineBars.
    Q_INVOKABLE static QList<visualis::PlacedMarker> listMarkers(const QString &text, const visualis::RegionStyle &style,
                                                                 const QRectF &frame, QSizeF outputSize, int startSize,
                                                                 int pixelSize);
    // Returns the markers for text that is being typed in `font`, in a list of `style`. Each map has the marker's
    // `text`, the index `at` of its line's first word in the text, and `lead`, how far the marker's left edge is
    // from that word.
    Q_INVOKABLE static QVariantList typedMarkers(const QString &text, const visualis::RegionStyle &style, const QFont &font);
};

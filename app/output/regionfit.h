#pragma once

#include "output/scrollline.h"
#include "output/textlist.h"
#include "template/template.h"

#include <QFont>
#include <QList>
#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QString>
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
    // Returns drawnIndent for text that starts at `startSize` (#600).
    Q_INVOKABLE static int drawnIndent(const QString &text, const visualis::RegionStyle &style, bool styled,
                                       const QRectF &frame, QSizeF outputSize, int startSize);
    // Returns drawnMarkers. The sizes mean the same as in lineBars.
    Q_INVOKABLE static QList<visualis::PlacedMarker> drawnMarkers(const QString &text, const visualis::RegionStyle &style,
                                                                  bool styled, const QRectF &frame, QSizeF outputSize,
                                                                  int startSize, int pixelSize);
    // Returns whether the text scrolls, and its line in a view of `viewSize` (#599).
    Q_INVOKABLE static bool scrolls(const QString &text, const visualis::RegionStyle &style, bool styled);
    Q_INVOKABLE static visualis::ScrollLine scrollLine(const QString &text, const visualis::RegionStyle &style,
                                                       const QRectF &frame, QSizeF viewSize);
    // Returns typedList for a list of `style`.
    Q_INVOKABLE static visualis::TypedList typedList(const QString &text, const visualis::RegionStyle &style,
                                                     const QFont &font, double width);
};

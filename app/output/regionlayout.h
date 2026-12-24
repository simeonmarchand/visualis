#pragma once

#include "live/liveitem.h"
#include "template/template.h"

#include <QFont>
#include <QList>
#include <QObject>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QTextLayout>
#include <QtQml/qqmlregistration.h>

namespace visualis {

// Returns the size at which to measure the audience output's text, for the output's shape. The size is
// empty when `aspect` isn't a shape. It is always 1080 lines high, so the result is approximate. Font sizes
// are whole pixels, so text that only just fits here may not fit on a display of another height, and the
// reverse.
QSize measuringSize(qreal aspect);

// Lays text out where the audience output puts a region (AudienceLyrics.qml). The text wraps by word in the
// frame less the box's padding, with the style's font, letter spacing and line height.
class RegionLayout
{
public:
    struct Drawn {
        bool fits;   // no line is too wide, and they all end inside the box
        // True when QML's Text elides the text. Text does that when a second or later line ends below the
        // box, or when the only line is too wide. A single line that is too tall extends past the box but
        // isn't cut. The same is true of a long word among other lines.
        bool cut;
    };

    RegionLayout(const RegionStyle &style, QSizeF outputSize);

    QSizeF area() const { return m_area; }
    // Converts a fraction of the output's height to a font size. Fonts take only whole pixels.
    int pixelSize(double size) const;
    void setFontFamily(const QString &family) { m_font.setFamily(family); }
    // `asOutput` spaces the letters by the font's design metrics and measures the last line as Text does.
    // The splitter doesn't use it, so readings keep their current breaks.
    Drawn draw(const QString &text, int pixelSize, const QList<QTextLayout::FormatRange> &formats = {},
               bool asOutput = false) const;

private:
    QFont m_font;        // everything but the size
    QSizeF m_area;       // where text goes, in pixels
    double m_lineHeight;
    double m_outputHeight;
};

// Returns the largest whole font size, from the style's largest to its smallest, at which `region`'s text
// fits. <font size> tags keep their share of each size tried. Returns the smallest when none fits.
int fittedPixelSize(const ContentRegion &region, QSizeF outputSize);

// Returns whether the audience output cuts off the end of `region`'s text. This is C++ because laying out
// one long slide in a hidden AudienceLyrics takes up to 70 ms (#583). tst_regionlayout compares the answer
// with the real AudienceLyrics.
bool textIsCut(const ContentRegion &region, QSize outputSize);

} // namespace visualis

// Gives AudienceLyrics the size to draw text with <font size> tags (verse numbers, small capitals).
// Text.Fit can't find it, because Qt sizes the tags once, from the size that Fit starts at (#592).
class RegionFit : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;
    // Returns fittedPixelSize for StyledText `text` in `frame`, which replaces the style's own.
    Q_INVOKABLE int pixelSize(const QString &text, const visualis::RegionStyle &style, const QRectF &frame,
                              QSizeF outputSize) const;
};

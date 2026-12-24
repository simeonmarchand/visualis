#pragma once

#include "live/liveitem.h"
#include "template/template.h"

#include <QFont>
#include <QList>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QTextLayout>

namespace visualis {

// The size that the audience output's text is measured at, for its shape. Empty when `aspect` isn't a
// shape. It is always 1080 lines high, which is approximate: font sizes are whole pixels, so text right at
// the edge can fit on a display of another height and not here, or the other way round.
QSize measuringSize(qreal aspect);

// Lays text out where the audience output puts a region (AudienceLyrics.qml): word wrap in the frame less
// the box's padding, with the style's font, letter spacing and line height.
class RegionLayout
{
public:
    struct Drawn {
        bool fits;   // no line is too wide, and they all end inside the box
        // QML's Text elides it: a second or later line ends below the box, or the only line is too wide. One
        // line that is too tall, or a long word among other lines, runs past the box but isn't cut.
        bool cut;
    };

    RegionLayout(const RegionStyle &style, QSize outputSize);

    QSizeF area() const { return m_area; }
    // A size given as a fraction of the output's height, in the whole pixels that fonts take.
    int pixelSize(double size) const;
    void setFontFamily(const QString &family) { m_font.setFamily(family); }
    // `asOutput` spaces the letters by the font's design metrics, as Text does. The splitter doesn't, so
    // that readings keep the breaks they have.
    Drawn draw(const QString &text, int pixelSize, const QList<QTextLayout::FormatRange> &formats = {},
               bool asOutput = false) const;

private:
    QFont m_font;        // everything but the size
    QSizeF m_area;       // where text goes, in pixels
    double m_lineHeight;
    int m_outputHeight;
};

// Whether the audience output cuts off the end of `region`'s text. It is worked out in C++ because laying
// the text out in a hidden AudienceLyrics takes up to 70 ms for one long slide (#583).
// tst_regionlayout compares the answer with the real AudienceLyrics.
bool textIsCut(const ContentRegion &region, QSize outputSize);

} // namespace visualis

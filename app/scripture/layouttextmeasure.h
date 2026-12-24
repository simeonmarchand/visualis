#pragma once

#include "live/liveitem.h"
#include "scripture/passage.h"
#include "template/template.h"

#include <QFont>
#include <QSize>
#include <QSizeF>

namespace visualis {

// Measures text as the audience output lays out a region (AudienceLyrics.qml): word wrap in
// the frame less the box's padding, with the style's font, letter spacing and line
// height. The caller resolves the style (chooseTemplate, overrides, effectiveStyle) and
// passes an output size with the audience output's aspect ratio.
class LayoutTextMeasure : public TextMeasure
{
public:
    LayoutTextMeasure(const RegionStyle &style, QSize outputSize);
    bool fits(const QString &text, double size) const override;
    // Whether the output cuts off the end of `region`, whose style is this measure's: at the smallest
    // size, QML's Text elides it. Unlike fits(), this reads line breaks and styled text.
    bool cuts(const ContentRegion &region) const;

private:
    QFont m_font;        // everything but the size
    QSizeF m_area;       // where text goes, in pixels
    double m_lineHeight;
    int m_outputHeight;
};

// LayoutTextMeasure::cuts for the region's own style.
bool textIsCut(const ContentRegion &region, QSize outputSize);

} // namespace visualis

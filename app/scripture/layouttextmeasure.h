#pragma once

#include "scripture/passage.h"
#include "template/template.h"

#include <QFont>
#include <QSize>
#include <QSizeF>

namespace visualis {

// Measures text as the audience output lays out a region (AudienceLyrics.qml): word wrap in
// the frame less the box fill's padding, with the style's font, letter spacing and line
// height. The caller resolves the style (chooseTemplate, overrides, effectiveStyle) and
// passes an output size with the audience output's aspect ratio.
class LayoutTextMeasure : public TextMeasure
{
public:
    LayoutTextMeasure(const RegionStyle &style, QSize outputSize);
    bool fits(const QString &text, double size) const override;

private:
    QFont m_font;        // everything but the size
    QSizeF m_area;       // where text goes, in pixels
    double m_lineHeight;
    int m_outputHeight;
};

} // namespace visualis

#pragma once

#include "output/regionlayout.h"
#include "scripture/passage.h"

#include <QSize>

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

private:
    RegionLayout m_layout;
};

} // namespace visualis

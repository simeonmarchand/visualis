#include "scripture/layouttextmeasure.h"

namespace visualis {

LayoutTextMeasure::LayoutTextMeasure(const RegionStyle &style, QSize outputSize)
    : m_layout(style, outputSize)
{
}

bool LayoutTextMeasure::fits(const QString &text, double size) const
{
    return m_layout.draw(text, m_layout.pixelSize(size)).fits;
}

} // namespace visualis

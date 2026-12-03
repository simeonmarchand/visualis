#include "scripture/layouttextmeasure.h"

#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>

namespace visualis {

LayoutTextMeasure::LayoutTextMeasure(const RegionStyle &style, QSize outputSize)
    : m_lineHeight(style.lineHeight), m_outputHeight(outputSize.height())
{
    const double width = outputSize.width() * style.frame.width();
    const double height = outputSize.height() * style.frame.height();
    // As AudienceLyrics.qml's padPx: the fill's padding, capped so some frame is left.
    const double padding = style.fill.enabled
        ? std::min(std::round(m_outputHeight * style.fill.padding),
                   std::floor(std::max(0.0, std::min(width, height) - 2) / 2))
        : 0.0;
    m_area = QSizeF(width - 2 * padding, height - 2 * padding);

    if (!style.fontFamily.isEmpty())
        m_font.setFamily(style.fontFamily);
    m_font.setWeight(QFont::Weight(style.weight));
    m_font.setItalic(style.italic);
    m_font.setUnderline(style.underline);
    m_font.setStrikeOut(style.strikeout);
    m_font.setCapitalization(QFont::Capitalization(style.fontCapitalization()));
    // The output spaces letters by the size the text would have before shrinking.
    const int targetPixelSize = std::max(1, int(std::round(m_outputHeight * style.maxSize)));
    m_font.setLetterSpacing(QFont::AbsoluteSpacing, targetPixelSize * style.letterSpacing);
}

bool LayoutTextMeasure::fits(const QString &text, double size) const
{
    QFont font = m_font;
    font.setPixelSize(std::max(1, int(std::round(m_outputHeight * size))));

    QTextLayout layout(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    layout.setTextOption(option);

    double height = 0;
    bool wordTooWide = false;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(m_area.width());
        wordTooWide = wordTooWide || line.naturalTextWidth() > m_area.width();
        height += line.height() * m_lineHeight;   // as Text's proportional lineHeight
    }
    layout.endLayout();
    return !wordTooWide && height <= m_area.height();
}

} // namespace visualis

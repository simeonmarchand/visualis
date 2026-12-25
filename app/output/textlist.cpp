#include "output/textlist.h"

#include <QFontMetricsF>

#include <algorithm>
#include <cmath>

namespace visualis {

QList<ListMarker> listMarkers(TextList list, const QString &text)
{
    QList<ListMarker> markers;
    if (list == TextList::None)
        return markers;
    bool lineHasMarker = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c == QLatin1Char('\n') || c == QChar::LineSeparator || c == QChar::ParagraphSeparator) {
            lineHasMarker = false;
        } else if (!lineHasMarker && !c.isSpace()) {
            lineHasMarker = true;
            markers << ListMarker{i, list == TextList::Bullet ? QString(QChar(0x2022))
                                                              : QStringLiteral("%1.").arg(markers.size() + 1)};
        }
    }
    return markers;
}

double markerLead(const ListMarker &marker, const QFont &words)
{
    QFont font = words;
    font.setUnderline(false);
    font.setStrikeOut(false);
    font.setCapitalization(QFont::MixedCase);
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    return QFontMetricsF(font).horizontalAdvance(marker.text) + 0.35 * words.pixelSize();
}

int listIndent(const QList<ListMarker> &markers, const QFont &words, double width)
{
    double largest = 0;
    for (const ListMarker &marker : markers)
        largest = std::max(largest, markerLead(marker, words));
    return int(std::min(std::ceil(largest), std::floor(width / 2)));
}

TypedList typedList(TextList list, const QString &text, const QFont &font, double width)
{
    const QList<ListMarker> markers = listMarkers(list, text);
    TypedList typed;
    typed.indent = listIndent(markers.isEmpty() ? listMarkers(list, QStringLiteral("a")) : markers, font, width);
    for (const ListMarker &marker : markers)
        typed.markers << TypedMarker{marker, markerLead(marker, font)};
    return typed;
}

} // namespace visualis

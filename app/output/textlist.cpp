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

QFont markerFont(QFont words)
{
    words.setUnderline(false);
    words.setStrikeOut(false);
    words.setCapitalization(QFont::MixedCase);
    words.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    return words;
}

double markerGap(int pixelSize)
{
    return 0.35 * pixelSize;
}

int listIndent(const QList<ListMarker> &markers, const QFont &words, double width)
{
    if (markers.isEmpty())
        return 0;
    const QFontMetricsF metrics(markerFont(words));
    double widest = 0;
    for (const ListMarker &marker : markers)
        widest = std::max(widest, metrics.horizontalAdvance(marker.text));
    return int(std::min(std::ceil(widest + markerGap(words.pixelSize())), std::floor(width / 2)));
}

} // namespace visualis

#include "output/regionfit.h"

#include "output/textlist.h"

#include <QFontMetricsF>

namespace {

visualis::ContentRegion regionOf(const QString &text, const visualis::RegionStyle &style, bool styled, const QRectF &frame)
{
    visualis::ContentRegion region{text, style, styled, 0};
    region.style.frame = frame;
    return region;
}

} // namespace

int RegionFit::pixelSize(const QString &text, const visualis::RegionStyle &style, bool styled, const QRectF &frame,
                         QSizeF viewSize, qreal outputAspect)
{
    return visualis::fittedPixelSize(regionOf(text, style, styled, frame), viewSize, outputAspect);
}

QList<QRectF> RegionFit::lineBars(const QString &text, const visualis::RegionStyle &style, bool styled,
                                  const QRectF &frame, QSizeF outputSize, int startSize, int pixelSize)
{
    return visualis::lineBars(regionOf(text, style, styled, frame), outputSize, startSize, pixelSize);
}

int RegionFit::listIndent(const QString &text, const visualis::RegionStyle &style, const QRectF &frame, QSizeF outputSize,
                          int startSize)
{
    return visualis::listIndent(regionOf(text, style, false, frame), outputSize, startSize);
}

QList<visualis::PlacedMarker> RegionFit::listMarkers(const QString &text, const visualis::RegionStyle &style,
                                                     const QRectF &frame, QSizeF outputSize, int startSize, int pixelSize)
{
    return visualis::drawnMarkers(regionOf(text, style, false, frame), outputSize, startSize, pixelSize);
}

QVariantList RegionFit::typedMarkers(const QString &text, const visualis::RegionStyle &style, const QFont &font)
{
    const QFontMetricsF metrics(visualis::markerFont(font));
    QVariantList markers;
    for (const visualis::ListMarker &marker : visualis::listMarkers(style.list, text)) {
        const double lead = metrics.horizontalAdvance(marker.text) + visualis::markerGap(font.pixelSize());
        markers << QVariantMap{{"text", marker.text}, {"at", marker.at}, {"lead", lead}};
    }
    return markers;
}

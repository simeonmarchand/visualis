#include "output/regionfit.h"

#include "output/regionlayout.h"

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

int RegionFit::drawnIndent(const QString &text, const visualis::RegionStyle &style, bool styled, const QRectF &frame,
                           QSizeF outputSize, int startSize)
{
    return visualis::drawnIndent(regionOf(text, style, styled, frame), outputSize, startSize);
}

QList<visualis::PlacedMarker> RegionFit::drawnMarkers(const QString &text, const visualis::RegionStyle &style, bool styled,
                                                      const QRectF &frame, QSizeF outputSize, int startSize, int pixelSize)
{
    return visualis::drawnMarkers(regionOf(text, style, styled, frame), outputSize, startSize, pixelSize);
}

bool RegionFit::scrolls(const QString &text, const visualis::RegionStyle &style, bool styled)
{
    return visualis::ContentRegion{text, style, styled, 0}.scrolls();
}

visualis::ScrollLine RegionFit::scrollLine(const QString &text, const visualis::RegionStyle &style, const QRectF &frame,
                                           QSizeF viewSize)
{
    return visualis::scrollLine(regionOf(text, style, false, frame), viewSize);
}

visualis::TypedList RegionFit::typedList(const QString &text, const visualis::RegionStyle &style, const QFont &font,
                                         double width)
{
    return visualis::typedList(style.list, text, font, width);
}

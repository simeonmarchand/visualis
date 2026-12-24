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

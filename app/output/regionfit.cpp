#include "output/regionfit.h"

#include "output/regionlayout.h"

int RegionFit::pixelSize(const QString &text, const visualis::RegionStyle &style, const QRectF &frame,
                         QSizeF outputSize)
{
    visualis::ContentRegion region{text, style, true, 0};
    region.style.frame = frame;
    return visualis::fittedPixelSize(region, outputSize);
}

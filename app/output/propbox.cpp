#include "output/propbox.h"

#include "output/regionlayout.h"

#include <QTextLayout>

#include <algorithm>
#include <cmath>

using namespace visualis;

namespace {

constexpr double kMargin = 0.03;
// Fractions of the output's height.
constexpr double kFillPadding = 0.015;
constexpr double kFillRadius = 0.01;
constexpr double kSmallestText = 0.015;

RegionStyle styleOf(const Prop &prop)
{
    RegionStyle style = builtInLyricsTemplate().region(QStringLiteral("main"))->style;
    style.maxSize = prop.size;
    style.minSize = std::min(kSmallestText, prop.size);
    style.weight = prop.bold ? 700 : 400;
    style.color = prop.color;
    constexpr HAlign kAcross[] = {HAlign::Left, HAlign::Center, HAlign::Right};
    style.hAlign = kAcross[int(prop.place) % 3];
    style.vAlign = VAlign::Center;
    if (prop.fill) {
        style.fill = {.enabled = true, .radius = kFillRadius, .padding = kFillPadding};
        style.shadow.enabled = false;   // the box already sets the words off
    }
    return style;
}

} // namespace

namespace visualis {

QSizeF propSpace(double outputAspect)
{
    const double margin = kMargin * std::min(outputAspect, 1.0);   // of the output's height
    return {1 - 2 * margin / outputAspect, 1 - 2 * margin};
}

QRectF propFrame(PropPlace place, QSizeF box, double outputAspect)
{
    const QSizeF space = propSpace(outputAspect);
    const QSizeF size = box.boundedTo(space);
    const auto along = [](int third, double room, double length) {
        return (1 - room) / 2 + (room - length) * third / 2;
    };
    return {QPointF(along(int(place) % 3, space.width(), size.width()), along(int(place) / 3, space.height(), size.height())),
            size};
}

QRectF propPictureFrame(PropPlace place, double size, double pictureAspect, double outputAspect)
{
    if (!(pictureAspect > 0))
        return {};
    const QSizeF space = propSpace(outputAspect);
    const double tallness = outputAspect / pictureAspect;   // the frame's height over its width
    const double width = std::min({size, space.width(), space.height() / tallness});
    return propFrame(place, {width, width * tallness}, outputAspect);
}

} // namespace visualis

Content PropBox::words(const LiveProp &live, qreal outputAspect)
{
    const QSizeF output = measuringSize(outputAspect);
    if (live.isPicture() || output.isEmpty())
        return {};
    RegionStyle style = styleOf(live.prop);
    const QSizeF space = propSpace(outputAspect);
    style.frame = QRectF(QPointF(), space);

    const RegionLayout layout(style, output);
    QTextLayout text(QString(live.prop.text).replace(u'\n', QChar::LineSeparator));
    layout.prepare(text, layout.pixelSize(style.maxSize), {}, true);
    double widest = 0, height = 0;
    const bool fits = layout.layOutLines(text, layout.area(), [&](const QTextLine &line, double bottom) {
        widest = std::max(widest, line.naturalTextWidth());
        height = bottom;
    });
    // Text measures in whole pixels at its own size, so the box is slightly larger than the text. Otherwise a
    // smaller view could wrap a line that fits here.
    const double padding = 2 * std::round(output.height() * style.boxPadding());
    const QSizeF box((widest * 1.01 + 2 + padding) / output.width(), (height + 2 + padding) / output.height());
    style.frame = propFrame(live.prop.place, fits ? box : space, outputAspect);

    Content content;
    content.regions.insert(QStringLiteral("main"), {live.prop.text, style});
    return content;
}

QRectF PropBox::pictureFrame(const LiveProp &live, QSizeF picture, qreal outputAspect)
{
    if (picture.isEmpty() || !(outputAspect > 0))
        return {};
    return propPictureFrame(live.prop.place, live.prop.size, picture.width() / picture.height(), outputAspect);
}

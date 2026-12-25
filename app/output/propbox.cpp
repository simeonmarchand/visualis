#include "output/propbox.h"

#include "output/regionlayout.h"

#include <QTextLayout>

#include <algorithm>
#include <cmath>

using namespace visualis;

namespace {

// Of the output's height.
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
    const bool fits = layout.layOutLines(text, [&](const QTextLine &line, double bottom) {
        widest = std::max(widest, line.naturalTextWidth());
        height = bottom;
    });
    // Text measures in whole pixels at its own size, so the box has a little room to spare. Without it, a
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

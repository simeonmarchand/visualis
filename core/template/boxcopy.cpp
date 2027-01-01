#include "boxcopy.h"

#include "template/boxgeometry.h"
#include "template/templatejson.h"

#include <QRegularExpression>

#include <algorithm>
#include <functional>

namespace visualis {

namespace {

// Returns `text`. If `taken` says another box has it, returns the same text with the next free number after `separator`.
// If `text` already ends in a number, that number is increased, so "text2" gives "text3".
QString numberedUntilFree(const QString &text, const QString &separator, const std::function<bool(const QString &)> &taken)
{
    if (!taken(text))
        return text;
    static const QRegularExpression numbered(QStringLiteral("^(.*\\D)(\\d{1,4})$"),
                                             QRegularExpression::DotMatchesEverythingOption);
    QString base = text;
    int n = 1;
    if (const QRegularExpressionMatch match = numbered.match(text);
        match.hasMatch() && match.captured(1).endsWith(separator)) {
        base = match.captured(1).chopped(separator.size());
        n = match.captured(2).toInt();
    }
    QString next;
    do {
        const QString suffix = separator + QString::number(++n);
        next = base.left(templatelimits::kTextLength - suffix.size()) + suffix;
    } while (taken(next));
    return next;
}

// Whether a box of `tmpl`, or the one in `held`, has a given value in `field`, for numberedUntilFree.
std::function<bool(const QString &)> takenIn(const Template &tmpl, const std::optional<CopiedBox> &held,
                                             QString TextRegion::*field)
{
    return [&tmpl, &held, field](const QString &value) {
        return (held && held->region.*field == value)
            || std::ranges::any_of(tmpl.regions, [&](const TextRegion &r) { return r.*field == value; });
    };
}

} // namespace

std::optional<CopiedBox> copiedBox(const Template &tmpl, const QString &id)
{
    const TextRegion *r = tmpl.region(id);
    return r ? std::optional(CopiedBox{*r, tmpl.kind, tmpl.creditSlides}) : std::nullopt;
}

QString limitRefusal(const Template &tmpl)
{
    return tmpl.regions.size() < templatelimits::kRegions
        ? QString() : QStringLiteral("A template can have at most %1 boxes.").arg(templatelimits::kRegions);
}

QString sourceRefusal(TemplateKind kind, RegionSource source)
{
    return canShowSource(kind, source)
        ? QString() : QStringLiteral("Only a stage box can show \"%1\".").arg(regionSourceLabel(source));
}

QString copyRefusal(const Template &tmpl, const CopiedBox &box)
{
    const TextRegion &region = box.region;
    if (const QString refusal = limitRefusal(tmpl); !refusal.isEmpty())
        return refusal;
    if (region.source == RegionSource::FixedText)
        return {};
    if (box.kind == TemplateKind::Stage) {
        if (tmpl.kind == TemplateKind::Stage)
            return {};   // even a source this version doesn't know, whose name `extra` keeps
        if (region.source == RegionSource::Unknown)
            return QStringLiteral("\"%1\" is from a later version of Visualis, so it can't be copied here.").arg(region.name);
        return sourceRefusal(tmpl.kind, region.source);
    }
    // On a stage, the main box shows the current slide. The others, such as a reading's reference, have no source there.
    if (tmpl.kind == TemplateKind::Stage && region.id == kMainRegionId)
        return {};
    if (!fillsRegion(tmpl.kind, region.id)) {
        if (box.kind == tmpl.kind)
            return {};   // only a later version can have put it there, and its own kind of template can take it back
        return QStringLiteral("This kind of template can't show \"%1\".").arg(region.name);
    }
    if (tmpl.region(region.id))
        return QStringLiteral("A template can have only one box that shows what \"%1\" does.").arg(region.name);
    return {};
}

QString freeRegionId(const Template &tmpl, const QString &id, const std::optional<CopiedBox> &held)
{
    return numberedUntilFree(id, {}, takenIn(tmpl, held, &TextRegion::id));
}

QString freeRegionName(const Template &tmpl, const QString &name, const std::optional<CopiedBox> &held)
{
    return numberedUntilFree(name, QStringLiteral(" "), takenIn(tmpl, held, &TextRegion::name));
}

QString insertCopy(Template &tmpl, const CopiedBox &box, qsizetype at, const std::optional<CopiedBox> &held)
{
    TextRegion region = box.region;
    if (tmpl.kind != TemplateKind::Stage)
        region.hidden = false;   // nothing there could show it again
    // Without a credit box, the template's credit is off.
    if (tmpl.kind == TemplateKind::Lyrics && region.id == kCreditRegionId && !tmpl.region(kCreditRegionId))
        tmpl.creditSlides = box.creditSlides;
    region.id = freeRegionId(tmpl, region.id, held);
    region.name = freeRegionName(tmpl, region.name, held);
    QList<QRectF> taken;
    for (const TextRegion &r : tmpl.regions)
        taken << r.style.frame;
    region.style.frame = freeFrameNear(region.style.frame, region.style.rotation, taken);
    tmpl.regions.insert(at, region);
    return region.id;
}

} // namespace visualis

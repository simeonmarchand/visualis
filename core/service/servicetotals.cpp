#include "service/servicetotals.h"

namespace visualis {

std::optional<qint64> runningTime(const ServiceItem &item, const MediaSnapshot &media)
{
    if (item.kind != ServiceItem::Kind::Media)
        return 0;
    const auto asset = media.assets.constFind(item.ref);
    if (asset == media.assets.cend())
        return std::nullopt;
    if (asset->kind != MediaAsset::Kind::Video)
        return 0;
    return asset->durationMs > 0 ? std::optional<qint64>(asset->durationMs) : std::nullopt;
}

QString serviceTotals(const QList<ServiceItem> &items, const MediaSnapshot &media)
{
    int count = 0;
    int unknown = 0;
    qint64 known = 0;
    for (const ServiceItem &it : items) {
        if (it.kind == ServiceItem::Kind::Header)
            continue;
        ++count;
        if (const std::optional<qint64> length = runningTime(it, media))
            known += (*length + 500) / 1000 * 1000;   // as each row shows it, so they add up
        else
            ++unknown;
    }
    QString text = count == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(count);
    if (known > 0)
        text += (unknown > 0 ? QStringLiteral(" · at least %1 of media") : QStringLiteral(" · %1 of media"))
                    .arg(durationText(known));
    else if (unknown > 0)
        text += QStringLiteral(" · media length unknown");
    return text;
}

} // namespace visualis

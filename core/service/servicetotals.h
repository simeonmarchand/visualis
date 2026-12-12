#pragma once

#include "media/mediaresolve.h"
#include "service/service.h"

#include <QList>
#include <QString>

#include <optional>

namespace visualis {

// How long the item plays for, as `media` has it (#409): a media item's video's length; 0 for
// an image or any other kind of item; none when it isn't known (the probe couldn't tell, or
// the asset is no longer in the library). Backgrounds loop, so they never count.
std::optional<qint64> runningTime(const ServiceItem &item, const MediaSnapshot &media);

// The service's item count and media time, for the operator: "5 items", "5 items · 12:30 of
// media". Headers aren't items. "at least 12:30" when a media item's length isn't known,
// "media length unknown" when none is.
QString serviceTotals(const QList<ServiceItem> &items, const MediaSnapshot &media);

} // namespace visualis

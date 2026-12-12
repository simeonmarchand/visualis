#pragma once

#include "media/mediaresolve.h"
#include "service/service.h"

#include <QList>
#include <QString>

#include <optional>

namespace visualis {

// How long the item plays, according to `media` (#409). A media item plays for its video's
// length. An image or any other kind of item plays for 0. The result is none when the length
// isn't known, because the probe couldn't tell, the asset is no longer in the library, or no
// file is linked yet (an imported Planning Center media item).
// Backgrounds loop, so they never count.
std::optional<qint64> runningTime(const ServiceItem &item, const MediaSnapshot &media);

// The service's item count and media time, for the operator: "5 items", "5 items · 12:30 of
// media". Headers aren't items. The text reads "at least 12:30" when one media item's length
// isn't known, and "media length unknown" when no media item's length is known.
QString serviceTotals(const QList<ServiceItem> &items, const MediaSnapshot &media);

} // namespace visualis

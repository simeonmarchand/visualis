#pragma once

#include "live/liveitem.h"
#include "scripture/expansion.h"
#include "service/service.h"

namespace visualis {

// A service item as ServiceList renders it.
struct RenderedItem {
    LiveItem live;                  // its `source` is always set
    ScriptureExpansion expansion;   // a reading's: its verses, translation and warnings; else empty

    const ServiceItem &item() const { return *live.source; }   // as stored
};

// Returns why the item shows nothing, or only a part, when it should show more. A printed sheet (#432) and an
// export of slides (#606) report it. Returns "" when nothing is missing.
QString whyIncomplete(const RenderedItem &item);

} // namespace visualis

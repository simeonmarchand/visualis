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

} // namespace visualis

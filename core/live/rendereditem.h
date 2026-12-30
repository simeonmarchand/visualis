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

// Whether `live` is a song from the library that shows no words of its own in this service (#633). Its slides
// can be missing or all blank. Its lyrics can also be on disabled slides, or in groups that its order doesn't
// play. This is false for a song that shows a background set on a slide or its group, because that song can be
// an instrumental. It is also false for a song that couldn't load, because that song already has an error.
bool hasNoLyrics(const LiveItem &live);

// Returns why the item shows nothing, or only a part, when it should show more. A printed sheet (#432) and a
// slide export (#606) include this in their reports. Returns "" when nothing is missing.
QString whyIncomplete(const RenderedItem &item);

} // namespace visualis

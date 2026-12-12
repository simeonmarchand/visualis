#pragma once

#include "presentation/presentation.h"
#include "service/service.h"
#include "song/song.h"

namespace visualis {

// The song a presentation item shows (#345), as scripture's expansion is for a reading: titled
// as the item, with one group (the item's id, labelled with its title) holding one blank slide
// per rendered slide, each slide's image in its override (overrides.h "image") as an absolute
// path inside `mediaFolder`. A slide whose file isn't valid, or would resolve outside the
// folder, keeps its place with no image. liveItem renders it, and the journal keeps it, so
// recovery shows the same slides without the library.
Song presentationSong(const ServiceItem &item, const Presentation &presentation, const QString &mediaFolder);

} // namespace visualis

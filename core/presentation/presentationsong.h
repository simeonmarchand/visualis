#pragma once

#include "presentation/presentation.h"
#include "service/service.h"
#include "song/song.h"

namespace visualis {

// The song a presentation item shows (#345), the way scripture's expansion is the song for a
// reading. The song has the item's title and one group. The group's id is the item's id, its
// label is the item's title, and it holds one blank slide per rendered slide.
// Group::slideImages holds each slide's image as an absolute path inside `mediaFolder`. A
// slide whose file isn't valid, or would resolve outside the folder, keeps its place with no
// image. Each slide's speaker notes are its slide override's "notes" (#346), as a song slide's
// are, so the stage display shows them. liveItem renders this song and the journal saves it, so recovery shows the same
// slides without the library.
Song presentationSong(const ServiceItem &item, const Presentation &presentation, const QString &mediaFolder);

} // namespace visualis

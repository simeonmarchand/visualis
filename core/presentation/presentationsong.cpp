#include "presentation/presentationsong.h"

#include "media/mediafiles.h"
#include "template/overrides.h"

namespace visualis {

Song presentationSong(const ServiceItem &item, const Presentation &presentation, const QString &mediaFolder)
{
    Song song;
    song.title = item.title;
    Group group{item.id, item.title, {}, {}};
    for (const PresentationSlide &s : presentation.slides) {
        group.slides << QString();
        group.slideImages << (s.file.isEmpty() ? QString() : containedPath(mediaFolder, s.file));
        QJsonObject slideOverride;
        // Cut to the slide-notes limit, because setSlideNotes refuses longer notes.
        overrides::setSlideNotes(slideOverride, s.notes.left(overrides::kMaxNotesLength));
        group.slideOverrides << slideOverride;
    }
    song.groups = {group};
    return song;
}

} // namespace visualis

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
        QJsonObject slideOverride;
        if (!s.file.isEmpty())
            overrides::setSlideImage(slideOverride, containedPath(mediaFolder, s.file));
        group.slideOverrides << slideOverride;
    }
    song.groups = {group};
    return song;
}

} // namespace visualis

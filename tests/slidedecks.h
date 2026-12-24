#pragma once

#include "live/liveitem.h"
#include "template/overrides.h"

#include <utility>

// Service items with synthetic slides, for the tests of the slide timer (#377).
namespace visualis::testdecks {

inline SlideBackground color(const QString &value)
{
    return {*parseBackground(value), {}, SlideBackground::Source::Item};
}

// An item with `slides` slides that carry text.
inline LiveItem textDeck(int slides, const std::optional<SlideAdvance> &advance = {})
{
    LiveItem item;
    item.source = ServiceItem{};
    item.source->id = QUuid::createUuid();
    item.source->kind = ServiceItem::Kind::Text;
    item.source->title = item.song.title = QStringLiteral("Announcements");
    overrides::setSlideAdvance(item.source->overrides, advance);
    for (int i = 0; i < slides; ++i) {
        LiveSlide slide;
        slide.slide.groupId = item.id();
        slide.slide.indexInGroup = i;
        slide.content = Content{};
        slide.content->regions["main"].text = QStringLiteral("Slide %1").arg(i + 1);
        item.slides << slide;
    }
    return item;
}

// An item whose slides carry only a background, as a media item's do.
inline LiveItem mediaDeck(int slides, const std::optional<SlideAdvance> &advance = {})
{
    LiveItem item = textDeck(slides, advance);
    for (int i = 0; i < slides; ++i) {
        item.slides[i].content.reset();
        item.slides[i].background = color(QStringLiteral("#00000%1").arg(i + 1));
    }
    return item;
}

inline void makeLowerThird(LiveSlide &slide)
{
    slide.lowerThird = std::exchange(slide.content, std::nullopt);
}

inline LiveItem lowerThirdDeck(int slides, const std::optional<SlideAdvance> &advance = {})
{
    LiveItem item = textDeck(slides, advance);
    for (LiveSlide &slide : item.slides)
        makeLowerThird(slide);
    return item;
}

} // namespace visualis::testdecks

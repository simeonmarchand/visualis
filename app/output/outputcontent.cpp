#include "output/outputcontent.h"

#include "background/backgroundplayer.h"
#include "live/audienceview.h"
#include "live/livemark.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"

#include <algorithm>

using namespace visualis;

namespace {

// What each output draws from the live state. These must match SlideImage, LivestreamDisplay and
// StageView.
bool audienceDrawsSomething(const LiveState &live)
{
    if (const LiveState::Cover cover = audienceCover(live); cover != LiveState::Cover::None)
        return cover == LiveState::Cover::Logo;
    return audienceDrawsLayers(live) || audienceDrawsProps(live);
}

bool livestreamDrawsSomething(const LiveState &live, const LivestreamLook &look)
{
    if (live.cover() != LiveState::Cover::None)
        return false;
    const Content lowerThird = live.lowerThird();
    return (look.showsLyrics() && !live.textCleared() && hasText(live.content()))
           || (!live.lowerThirdCleared() && lowerThird.showsOnLivestream() && hasText(lowerThird));
}

// Whether a stage box with this source draws something live. Black, the logo and cleared text affect
// only the audience mirror. The other boxes keep showing the slide, dimmed when its text is cleared.
// This switch has no default, so a missing source is a compile error (app/CMakeLists.txt).
bool stageBoxDrawsSomething(RegionSource source, const LiveState &live, const OutputController &outputs,
                            const BackgroundPlayer &player)
{
    switch (source) {
    case RegionSource::CurrentSlide: return !live.currentText().isEmpty();
    case RegionSource::CurrentSlideImage:
    case RegionSource::NextSlideImage: return live.hasSlide();
    case RegionSource::NextSlide:   // at the end, it says so
        return live.hasSlide() && (live.nextSlideIndex() < 0 || !live.nextText().isEmpty());
    case RegionSource::AudienceOutput: return !outputs.turnedOff().contains("audience") && audienceDrawsSomething(live);
    case RegionSource::ItemTitle: return !live.songTitle().isEmpty();
    case RegionSource::GroupName: return !live.groupLabel().isEmpty();
    case RegionSource::NextSlideGroup: return !live.nextSlideGroupLabel().isEmpty();
    case RegionSource::NextArrangementGroup: return !live.nextArrangementGroupLabel().isEmpty();
    case RegionSource::Notes: return !live.currentNotes().isEmpty();
    case RegionSource::NextSlideNotes: return !live.nextSlideNotes().isEmpty();
    case RegionSource::Message: return !live.stageMessage()->live().isNull();
    case RegionSource::Timer: return !live.stageTimer()->live().isNull();
    case RegionSource::ItemTime: return !live.itemTiming().isNull();
    case RegionSource::VideoTimeLeft: return !player.timeLeft().isEmpty();
    case RegionSource::Clock:
    case RegionSource::FixedText:
    case RegionSource::Unknown: return false;
    }
    return false;
}

} // namespace

bool OutputContent::drawsAnything(const QString &role) const
{
    if (!outputs || !live || !stage || !livestream || !player)
        return false;
    if (role == QLatin1String("audience"))
        return audienceDrawsSomething(*live);
    if (role == QLatin1String("livestream"))
        return livestreamDrawsSomething(*live, *livestream);
    const QList<RegionSource> boxes = stage->sources();
    return std::any_of(boxes.cbegin(), boxes.cend(), [this](RegionSource source) {
        return stageBoxDrawsSomething(source, *live, *outputs, *player);
    });
}

bool OutputContent::hasSomethingLive(const QString &role) const
{
    if (!drawsAnything(role))
        return false;
    if (role != QLatin1String("stage") || LiveMark::uncoveredLayersStateOf(*live) != LiveMark::Cleared)
        return true;
    if (showsProps(role))
        return true;
    // Every layer is cleared, so only a message or a timer can be live.
    const QList<RegionSource> boxes = stage->sources();
    return std::any_of(boxes.cbegin(), boxes.cend(), [this](RegionSource source) {
        return (source == RegionSource::Message || source == RegionSource::Timer)
               && stageBoxDrawsSomething(source, *live, *outputs, *player);
    });
}

bool OutputContent::showsProps(const QString &role) const
{
    if (!outputs || !live || !stage || !audienceDrawsProps(*live) || audienceCover(*live) != LiveState::Cover::None)
        return false;
    if (role == QLatin1String("stage"))
        return stage->sources().contains(RegionSource::AudienceOutput) && !outputs->turnedOff().contains("audience");
    return role == QLatin1String("audience");
}

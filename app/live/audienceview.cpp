#include "live/audienceview.h"

#include <algorithm>

using namespace visualis;

LiveState::Cover audienceCover(const LiveState &live)
{
    if (live.cover() == LiveState::Cover::Logo && live.logoSource().isEmpty())
        return LiveState::Cover::Black;
    return live.cover();
}

bool hasText(const Content &layer)
{
    return std::any_of(layer.regions.cbegin(), layer.regions.cend(), [](const ContentRegion &r) { return !r.text.isEmpty(); });
}

bool audienceDrawsProps(const LiveState &live)
{
    return live.props()->drawsSomething();
}

bool audienceDrawsLayers(const LiveState &live)
{
    const Content content = live.content(), lowerThird = live.lowerThird();
    return (!live.textCleared() && (hasText(content) || !content.image.isEmpty()))
           || (!live.backgroundCleared() && !live.background().background.isNull())
           || (!live.lowerThirdCleared() && lowerThird.showsOnMain() && hasText(lowerThird));
}

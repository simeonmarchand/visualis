// Where LiveState's Next goes, and what the stage shows of that slide in advance.
#include "live/livestate.h"

namespace visualis {

std::optional<LiveState::Step> LiveState::nextStep() const
{
    if (m_index + 1 < m_live.slides.size())
        return Step{true, itemIndex(), m_index + 1};
    return firstOfNextItem();
}

std::optional<LiveState::Step> LiveState::firstOfNextItem() const
{
    const int item = itemIndex();
    // At the end of an item that isn't in the service (a library song, or another service's
    // item still up), Next stops. With nothing live, it starts the service below.
    if (item < 0 && (m_live.source || !m_live.slides.isEmpty()))
        return std::nullopt;
    for (int i = item + 1; i < m_items.size(); ++i) {
        if (!m_items[i].slides.isEmpty())
            return Step{false, i, 0};
    }
    return std::nullopt;
}

std::optional<LiveState::Step> LiveState::nextArrangementGroupStep() const
{
    for (int i = m_index + 1; i < m_live.slides.size(); ++i) {
        if (startsGroup(m_live.slides, i))
            return Step{true, itemIndex(), i};
    }
    return firstOfNextItem();
}

int LiveState::nextItemIndex() const
{
    const std::optional<Step> step = nextStep();
    return step ? step->item : -1;
}

int LiveState::nextSlideIndex() const
{
    const std::optional<Step> step = nextStep();
    return step ? step->slide : -1;
}

QString LiveState::nextItemIdString() const
{
    const int n = nextItemIndex();
    return n >= 0 ? braceless(m_items[n].id()) : QString();
}

const LiveSlide *LiveState::lookAhead(const std::optional<Step> &step) const
{
    // With no slide showing, the stage shows no look-ahead, even though Next would start the
    // service.
    if (!step || !hasSlide())
        return nullptr;
    const LiveItem &item = step->inLiveItem ? m_live : m_items[step->item];
    return &item.slides[step->slide];
}

QString LiveState::nextText() const
{
    const std::optional<Step> step = nextStep();
    const LiveSlide *s = lookAhead(step);
    if (!s)
        return {};
    if (step->inLiveItem || !s->slide.text.isEmpty())
        return s->slide.text;
    return m_items[step->item].song.title;
}

bool LiveState::nextIsEndOfService() const
{
    return hasSlide() && itemIndex() >= 0 && !nextStep();
}

QString LiveState::nextSlideNotes() const
{
    const LiveSlide *s = lookAhead(nextStep());
    return s ? s->notes : QString();
}

QString LiveState::nextSlideGroupLabel() const
{
    const LiveSlide *s = lookAhead(nextStep());
    return s ? s->slide.groupLabel : QString();
}

QString LiveState::nextSlideGroupColor() const
{
    const LiveSlide *s = lookAhead(nextStep());
    return s ? s->slide.groupColor : QString();
}

Content LiveState::nextContent() const
{
    const LiveSlide *s = lookAhead(nextStep());
    return !s || keepsTextCleared(*s) ? Content{} : contentAfter(*s);
}

BackgroundRef LiveState::nextBackground() const
{
    const std::optional<Step> step = nextStep();
    const LiveSlide *s = lookAhead(step);
    if (!s)
        return {};
    // enterItem() retries a failed default in the next item.
    const BackgroundRef failedDefault = step->inLiveItem ? m_failedDefault : BackgroundRef();
    const LiveItem &item = step->inLiveItem ? m_live : m_items[step->item];
    if (const std::optional<SlideBackground> b = backgroundFor(*s, item, failedDefault))
        return b->background;
    return m_background.cleared ? BackgroundRef() : m_background.background;
}

QString LiveState::nextArrangementGroupLabel() const
{
    const LiveSlide *s = lookAhead(nextArrangementGroupStep());
    return s ? s->slide.groupLabel : QString();
}

QString LiveState::nextArrangementGroupColor() const
{
    const LiveSlide *s = lookAhead(nextArrangementGroupStep());
    return s ? s->slide.groupColor : QString();
}

} // namespace visualis

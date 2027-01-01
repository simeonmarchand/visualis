// Where LiveState's Next and a slide timer go, and what the stage shows of that slide in advance.
#include "live/livestate.h"

namespace visualis {

std::optional<LiveState::Step> LiveState::nextStep() const
{
    if (m_index + 1 < m_live.slides.size())
        return Step{true, itemIndex(), m_index + 1};
    return firstOfNextItem();
}

std::optional<LiveState::Step> LiveState::resolveAutoStep(SlideAdvance::Then then) const
{
    if (!hasSlide())
        return std::nullopt;
    const std::optional<Step> next = nextStep();
    if (next && next->inLiveItem)
        return next;
    if (then == SlideAdvance::Then::StartOver && m_live.slides.size() > 1)
        return Step{true, itemIndex(), 0};
    return then == SlideAdvance::Then::NextItem ? next : std::nullopt;
}

LiveState::AutoStep LiveState::autoStep(SlideAdvance::Then then) const
{
    const std::optional<Step> step = resolveAutoStep(then);
    if (!step)
        return {};
    // enterSlide() shows a cleared layer again when the slide carries that layer.
    const LiveSlide &slide = slideAt(*step);
    const Layers reveals{m_textCleared && !keepsTextCleared(slide), m_background.cleared && slide.background,
                         m_lowerThirdCleared && slide.lowerThird};
    const auto kind = !step->inLiveItem       ? AutoStep::Kind::NextItem
                    : step->slide > m_index ? AutoStep::Kind::NextSlide
                                            : AutoStep::Kind::StartOver;
    return {kind, reveals};
}

const LiveSlide &LiveState::slideAt(const Step &step) const
{
    return (step.inLiveItem ? m_live : m_items[step.item]).slides[step.slide];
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
    return step && hasSlide() ? &slideAt(*step) : nullptr;
}

QString LiveState::nextText() const
{
    const std::optional<Step> step = nextStep();
    const LiveSlide *s = lookAhead(step);
    if (!s)
        return {};
    // A reading's own slide text lacks its small capitals, so take what currentText() will give (#639).
    const ContentRegion main = s->previewContent().regions.value(QStringLiteral("main"));
    const QString text = main.styled ? main.plainText() : s->slide.text;
    if (step->inLiveItem || !text.isEmpty())
        return text;
    return m_items[step->item].song.title;
}

bool LiveState::nextIsEndOfService() const
{
    return hasSlide() && itemIndex() >= 0 && !nextStep();
}

QString LiveState::endText() const
{
    if (!hasSlide() || nextStep())
        return {};
    if (nextIsEndOfService())
        return QStringLiteral("(end of service)");
    // A song taken live from the library has no service item.
    switch (m_live.source ? m_live.source->kind : ServiceItem::Kind::Song) {
    case ServiceItem::Kind::Song: return QStringLiteral("(end of song)");
    case ServiceItem::Kind::Scripture: return QStringLiteral("(end of reading)");
    case ServiceItem::Kind::Presentation: return QStringLiteral("(end of presentation)");
    case ServiceItem::Kind::Media: return QStringLiteral("(end of media)");
    case ServiceItem::Kind::Text: return QStringLiteral("(end of text)");
    case ServiceItem::Kind::Header:
    case ServiceItem::Kind::Placeholder: break;   // these have no slides
    }
    return {};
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

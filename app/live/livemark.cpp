#include "live/livemark.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

// Whether what the live slide put on screen is still up, under any cover.
bool slideIsUp(const LiveState &live)
{
    const int index = live.slideIndex();
    if (index < 0)
        return live.slideCount() == 0;   // with nothing live, no slide has the mark
    const LiveSlide &slide = live.slides().at(index);
    if (slide.lowerThird)
        return !live.lowerThirdCleared();
    if (slide.content && (hasText(*slide.content) || !slide.content->image.isEmpty()))
        return !live.textCleared();
    const BackgroundLayer &background = live.storedBackground();
    // A media item is only its picture, so another background replaces it.
    if (!slide.content)
        return !background.cleared && slide.background && slide.background->background == background.background;
    // A blank slide shows only its background. With none of its own, all it has is its empty text layer.
    return slide.background ? !background.cleared : !live.textCleared();
}

LiveMark::State markFor(const LiveState &live)
{
    if (live.cover() == LiveState::Cover::Logo && !live.logoSource().isEmpty())
        return LiveMark::Logo;
    if (live.cover() != LiveState::Cover::None)   // a logo with no file shows black
        return LiveMark::Black;
    return slideIsUp(live) ? LiveMark::Live : LiveMark::Cleared;
}

} // namespace

bool hasText(const Content &layer)
{
    return std::any_of(layer.regions.cbegin(), layer.regions.cend(), [](const ContentRegion &r) { return !r.text.isEmpty(); });
}

LiveMark::LiveMark(LiveState *live, QObject *parent)
    : QObject(parent)
    , m_live(live)
{
    connect(live, &LiveState::changed, this, &LiveMark::update);
    update();
}

LiveMark *LiveMark::create(QQmlEngine *qml, QJSEngine *)
{
    return new LiveMark(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
}

QString LiveMark::text() const
{
    switch (m_state) {
    case Live: return QStringLiteral("LIVE");
    case Cleared: return QStringLiteral("CLEARED");
    case Black: return QStringLiteral("BLACK");
    case Logo: return QStringLiteral("LOGO");
    }
    return {};
}

void LiveMark::update()
{
    const State state = markFor(*m_live);
    if (state == m_state)
        return;
    m_state = state;
    emit changed();
}

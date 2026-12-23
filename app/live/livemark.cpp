#include "live/livemark.h"

#include "live/audienceview.h"

#include <QQmlEngine>

using namespace visualis;

namespace {

// The mark for the live slide itself, ignoring any cover.
LiveMark::State slideMark(const LiveState &live)
{
    const auto upIf = [](bool up) { return up ? LiveMark::Live : LiveMark::Cleared; };
    const int index = live.slideIndex();
    if (index < 0)
        return LiveMark::Cleared;
    const LiveSlide &slide = live.slides().at(index);
    if (slide.lowerThird) {
        if (live.lowerThirdCleared())
            return LiveMark::Cleared;
        return slide.lowerThird->showsOnMain() ? LiveMark::Live : LiveMark::Stream;
    }
    if (slide.content && (hasText(*slide.content) || !slide.content->image.isEmpty()))
        return upIf(!live.textCleared());
    const BackgroundLayer &background = live.storedBackground();
    // A media item is only its picture, so another background replaces it.
    if (!slide.content)
        return upIf(!background.cleared && slide.background && slide.background->background == background.background);
    // A blank slide shows only its background. If it has none of its own, it has only an empty text layer.
    return upIf(slide.background ? !background.cleared : !live.textCleared());
}

LiveMark::State markFor(const LiveState &live)
{
    switch (audienceCover(live)) {
    case LiveState::Cover::Black: return LiveMark::Black;
    case LiveState::Cover::Logo: return LiveMark::Logo;
    case LiveState::Cover::None: break;
    }
    return slideMark(live);
}

} // namespace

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
    case Stream: return QStringLiteral("STREAM");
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

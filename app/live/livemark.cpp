#include "live/livemark.h"

#include "live/audienceview.h"

#include <QQmlEngine>

#include <initializer_list>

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
    // A blank lower third with a background follows the background, below.
    if (slide.lowerThird && (hasText(*slide.lowerThird) || !slide.background)) {
        if (live.lowerThirdCleared())
            return LiveMark::Cleared;
        return slide.lowerThird->showsOnMain() ? LiveMark::Live : LiveMark::Stream;
    }
    if (slide.content && (hasText(*slide.content) || !slide.content->image.isEmpty()))
        return upIf(!live.textCleared());
    // A slide with no text shows only a background. If it has none, all it put up is an empty text layer.
    if (!slide.background)
        return upIf(slide.content && !live.textCleared());
    const BackgroundLayer &background = live.storedBackground();
    // A picture set on the slide or its item is what the slide shows, so another background replaces it.
    // An inherited background is only behind the slide.
    const bool replaced = slide.background->own() && slide.background->background != background.background;
    return upIf(!background.cleared && !background.background.isNull() && !replaced);
}

// The mark for every layer that's on, ignoring any cover. A blank slide that is itself live draws
// nothing and still counts, but one left up under a later slide doesn't.
LiveMark::State layersMark(const LiveState &live)
{
    const LiveMark::State slide = slideMark(live);
    if (audienceDrawsLayers(live) || slide == LiveMark::Live)
        return LiveMark::Live;
    const Content lowerThird = live.lowerThird();
    const bool streams = !live.lowerThirdCleared() && !lowerThird.showsOnMain() && hasText(lowerThird);
    return streams || slide == LiveMark::Stream ? LiveMark::Stream : LiveMark::Cleared;
}

// The mark for everything that's on, the props too, ignoring any cover.
LiveMark::State outputMark(const LiveState &live)
{
    return audienceDrawsProps(live) ? LiveMark::Live : layersMark(live);
}

// The mark for a cover, or `under` when nothing covers the audience output.
LiveMark::State coverOr(const LiveState &live, LiveMark::State under)
{
    switch (audienceCover(live)) {
    case LiveState::Cover::Black: return LiveMark::Black;
    case LiveState::Cover::Logo: return LiveMark::Logo;
    case LiveState::Cover::None: break;
    }
    return under;
}

QString wordFor(LiveMark::State state)
{
    switch (state) {
    case LiveMark::Live: return QStringLiteral("LIVE");
    case LiveMark::Cleared: return QStringLiteral("CLEARED");
    case LiveMark::Black: return QStringLiteral("BLACK");
    case LiveMark::Logo: return QStringLiteral("LOGO");
    case LiveMark::Stream: return QStringLiteral("STREAM");
    }
    return {};
}

QString longestOf(std::initializer_list<LiveMark::State> states)
{
    QString longest;
    for (const LiveMark::State state : states) {
        if (const QString word = wordFor(state); word.size() > longest.size())
            longest = word;
    }
    return longest;
}

} // namespace

LiveMark::LiveMark(LiveState *live, QObject *parent)
    : QObject(parent)
    , m_live(live)
{
    connect(live, &LiveState::changed, this, &LiveMark::update);
    connect(live->props(), &PropState::changed, this, &LiveMark::update);
    update();
}

LiveMark *LiveMark::create(QQmlEngine *qml, QJSEngine *)
{
    return new LiveMark(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
}

LiveMark::State LiveMark::stateOf(const LiveState &live)
{
    return coverOr(live, slideMark(live));
}

LiveMark::State LiveMark::uncoveredStateOf(const LiveState &live)
{
    return slideMark(live);
}

LiveMark::State LiveMark::uncoveredOutputStateOf(const LiveState &live)
{
    return outputMark(live);
}

LiveMark::State LiveMark::uncoveredLayersStateOf(const LiveState &live)
{
    return layersMark(live);
}

QString LiveMark::text() const
{
    return wordFor(m_state);
}

QString LiveMark::longestText()
{
    return longestOf({Live, Cleared, Black, Logo, Stream});
}

QString LiveMark::longestCoverText()
{
    return longestOf({Black, Logo});
}

QString LiveMark::offScreenReason() const
{
    switch (m_state) {
    case Live: return {};
    case Cleared: return QStringLiteral("cleared");
    case Black: return QStringLiteral("black");
    case Logo: return QStringLiteral("covered by the logo");
    case Stream: return QStringLiteral("on the livestream only");
    }
    return {};
}

QString LiveMark::sentence() const
{
    return onScreen() ? QStringLiteral("On screen now") : QStringLiteral("Live, but ") + offScreenReason();
}

QString LiveMark::outputText() const
{
    return wordFor(m_outputState);
}

void LiveMark::update()
{
    const State state = stateOf(*m_live);
    const State outputState = coverOr(*m_live, outputMark(*m_live));
    if (state == m_state && outputState == m_outputState)
        return;
    m_state = state;
    m_outputState = outputState;
    emit changed();
}

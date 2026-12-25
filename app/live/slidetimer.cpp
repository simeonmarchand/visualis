#include "live/slidetimer.h"

#include "live/stagetimer.h"
#include "output/testpattern.h"
#include "song/slidelist.h"
#include "template/overrides.h"

#include <QQmlEngine>

#include <utility>

using namespace visualis;
using Kind = LiveState::AutoStep::Kind;

SlideTimer::SlideTimer(LiveState *live, std::function<bool()> patternUp, QObject *parent)
    : QObject(parent)
    , m_live(live)
    , m_patternUp(std::move(patternUp))
{
    connect(&m_countdown, &Countdown::over, this, &SlideTimer::stepIfDue);
    connect(&m_countdown, &Countdown::ticked, this, &SlideTimer::show);
    if (!m_live)
        return;
    m_live->setToggleSlideTimer([self = QPointer(this)] { return self && self->toggle(); });
    connect(m_live, &LiveState::changed, this, &SlideTimer::update);
    connect(m_live, &LiveState::slideWentLive, this, &SlideTimer::slideWentLive);
    update();
}

SlideTimer *SlideTimer::create(QQmlEngine *qml, QJSEngine *)
{
    const QPointer pattern = qml->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
    auto *timer = new SlideTimer(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                                 [pattern] { return pattern && pattern->kind() != TestPattern::None; });
    if (pattern)
        connect(pattern, &TestPattern::changed, timer, &SlideTimer::update);
    return timer;
}

void SlideTimer::run()
{
    m_item = m_live->itemId();
    m_paused = false;
    m_ended = false;
    m_cleared = m_live->clearedLayers();
    m_countdown.stop();
}

bool SlideTimer::isPaused() const
{
    return m_paused || m_ended || m_item != m_live->itemId();
}

void SlideTimer::slideWentLive()
{
    const bool staysPaused = m_paused && m_item == m_live->itemId();
    run();
    m_paused = staysPaused;
    update();
}

bool SlideTimer::toggle()
{
    if (!m_live || m_step.kind == Kind::Stay)
        return false;
    if (isPaused())
        run();
    else
        m_paused = true;
    update();
    return true;
}

bool SlideTimer::waits() const
{
    if (m_live->cover() != LiveState::Cover::None || (m_patternUp && m_patternUp()))
        return true;
    // A layer cleared before the slide went live delays the step only if the step would show that layer again.
    // Only a slide shows a cleared lower third again, so one Clear All would otherwise stop every later run.
    const LiveState::Layers now = m_live->clearedLayers();
    return m_step.reveals != LiveState::Layers{} || (now.text && !m_cleared.text)
        || (now.background && !m_cleared.background) || (now.lowerThird && !m_cleared.lowerThird);
}

void SlideTimer::update()
{
    if (!m_live)
        return;
    const LiveItem &item = m_live->item();
    const std::optional<SlideAdvance> advance =
        item.source ? overrides::slideAdvance(item.source->overrides) : std::nullopt;
    if (!advance)
        run();   // so a timer the operator gives this item starts at once
    const SongSlide *current = m_live->currentSlide();
    const std::pair<QUuid, int> slide = current ? std::pair(current->groupId, current->indexInGroup)
                                                : std::pair(QUuid(), -1);
    const int seconds = !advance ? 0
        : overrides::ownSlideSeconds(item.source->overrides, slideKey(slide.first, slide.second))
              .value_or(advance->seconds);
    // Another slide's own time (#602) isn't a new setting for this one.
    const bool newSetting = advance != m_advance || (slide == m_slide && seconds != m_seconds);
    if (newSetting || slide != m_slide)
        m_countdown.stop();
    if (newSetting)
        m_ended = false;
    m_advance = advance;
    m_slide = slide;
    m_seconds = seconds;
    // If a layer is shown again and then cleared, that counts as a new clear.
    const LiveState::Layers now = m_live->clearedLayers();
    m_cleared.text &= now.text;
    m_cleared.background &= now.background;
    m_cleared.lowerThird &= now.lowerThird;

    m_step = advance ? m_live->autoStep(advance->then) : LiveState::AutoStep{};
    if (m_step.kind == Kind::Stay)
        m_ended = true;
    m_waits = waits();
    if (m_step.kind == Kind::Stay || isPaused() || m_waits)
        m_countdown.stop();
    else if (!m_countdown.running())
        m_countdown.start(m_seconds * 1000LL);
    show();
}

void SlideTimer::show()
{
    Shown shown;
    if (m_step.kind != Kind::Stay) {
        shown.active = true;
        shown.paused = isPaused();
        const QString what = m_step.kind == Kind::NextSlide ? QStringLiteral("Next slide in ")
                           : m_step.kind == Kind::StartOver ? QStringLiteral("Starts over in ")
                                                            : QStringLiteral("Next item in ");
        shown.text = shown.paused ? QStringLiteral("Paused")
                   : m_waits      ? QStringLiteral("Waiting")
                                  : what + formatReading(m_countdown.left(), true);
    }
    if (shown == m_shown)
        return;
    m_shown = shown;
    emit changed();
}

void SlideTimer::stepIfDue()
{
    if (!m_live)
        return;
    update();   // reads everything again, so nothing the operator just did is missed
    if (m_countdown.isOver())
        m_live->takeAutoStep(m_advance->then);
}

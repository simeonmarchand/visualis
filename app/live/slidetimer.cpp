#include "live/slidetimer.h"

#include "live/stagetimer.h"
#include "output/testpattern.h"
#include "template/overrides.h"

#include <QQmlEngine>

#include <algorithm>
#include <utility>

using namespace visualis;

SlideTimer::SlideTimer(LiveState *live, std::function<bool()> patternUp, QObject *parent)
    : QObject(parent)
    , m_live(live)
    , m_patternUp(std::move(patternUp))
{
    for (QTimer *timer : {&m_stepTimer, &m_textTimer}) {
        timer->setSingleShot(true);
        timer->setTimerType(Qt::PreciseTimer);
    }
    connect(&m_stepTimer, &QTimer::timeout, this, &SlideTimer::stepIfDue);
    connect(&m_textTimer, &QTimer::timeout, this, &SlideTimer::show);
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
    m_cleared = clearedNow();
    m_since.reset();
}

void SlideTimer::slideWentLive()
{
    const bool paused = m_paused && m_item == m_live->itemId();
    run();
    m_paused = paused;
    update();
}

bool SlideTimer::toggle()
{
    if (!m_live || m_step == SlideStep::Stay)
        return false;
    if (m_shown.paused)
        run();
    else
        m_paused = true;
    update();
    return true;
}

SlideTimer::Cleared SlideTimer::clearedNow() const
{
    return {m_live->textCleared(), m_live->backgroundCleared(), m_live->lowerThirdCleared()};
}

const LiveSlide *SlideTimer::nextSlide() const
{
    switch (m_step) {
    case SlideStep::Stay: return nullptr;
    case SlideStep::NextSlide: return &m_live->slides().at(m_live->slideIndex() + 1);
    case SlideStep::StartOver: return &m_live->slides().first();
    case SlideStep::NextItem: return &m_live->serviceItems().at(m_live->nextItemIndex()).slides.at(m_live->nextSlideIndex());
    }
    return nullptr;
}

bool SlideTimer::waits() const
{
    const LiveSlide *next = nextSlide();
    if (!next)
        return false;
    if (m_live->cover() != LiveState::Cover::None || (m_patternUp && m_patternUp()))
        return true;
    // While the background is cleared, nextBackgroundId() is only what Next would bring on, which can be
    // the service's default.
    const bool bringsBackground = next->background || (m_step != SlideStep::StartOver && !m_live->nextBackgroundId().isEmpty());
    const Cleared now = clearedNow();
    return (now.text && (!m_cleared.text || next->content))
        || (now.background && (!m_cleared.background || bringsBackground))
        || (now.lowerThird && (!m_cleared.lowerThird || next->lowerThird));
}

qint64 SlideTimer::left() const
{
    return m_since ? std::max<qint64>(0, m_advance->seconds * 1000LL - (m_clock() - *m_since)) : 0;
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
    if (advance != m_advance || slide != m_slide)
        m_since.reset();
    m_advance = advance;
    m_slide = slide;
    // A layer that's shown again and then cleared is a new clear.
    const Cleared now = clearedNow();
    m_cleared.text &= now.text;
    m_cleared.background &= now.background;
    m_cleared.lowerThird &= now.lowerThird;

    m_step = advance ? slideStepAfter(*advance, m_live->slideIndex(), m_live->slideCount(), m_live->nextItemIndex() >= 0)
                     : SlideStep::Stay;
    m_waits = waits();
    const bool paused = m_paused || m_item != m_live->itemId();
    if (m_step == SlideStep::Stay || paused || m_waits)
        m_since.reset();
    else if (!m_since)
        m_since = m_clock();
    if (m_since)
        m_stepTimer.start(int(left()));
    else
        m_stepTimer.stop();
    show();
}

void SlideTimer::show()
{
    Shown shown;
    if (m_step != SlideStep::Stay) {
        shown.active = true;
        shown.paused = m_paused || m_item != m_live->itemId();
        const QString what = m_step == SlideStep::NextSlide ? QStringLiteral("Next slide in ")
                           : m_step == SlideStep::StartOver ? QStringLiteral("Starts over in ")
                                                            : QStringLiteral("Next item in ");
        shown.text = shown.paused ? QStringLiteral("Paused")
                   : m_waits      ? QStringLiteral("Waiting")
                                  : what + formatReading(left(), true);
    }
    if (m_since && left() > 0)
        m_textTimer.start(int((left() - 1) % 1000 + 1));
    else
        m_textTimer.stop();
    if (shown == m_shown)
        return;
    m_shown = shown;
    emit changed();
}

void SlideTimer::stepIfDue()
{
    if (!m_live)
        return;
    update();   // the timer can be early, for example after the computer slept
    if (!m_since || left() > 0)
        return;
    if (m_step == SlideStep::StartOver)
        m_live->goToSlide(0);
    else
        m_live->next();
}

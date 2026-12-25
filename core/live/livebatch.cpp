#include "live/livestate.h"

#include "song/slidelist.h"
#include "template/overrides.h"

#include <QLoggingCategory>
#include <QScopedValueRollback>

#include <algorithm>
#include <utility>

// The part of LiveState that runs macros (#428). It holds the signals during a macro and records what the steps did.
// It also runs the macro of a slide that is taken live (#604).

namespace visualis {

namespace {

Q_LOGGING_CATEGORY(lcLive, "visualis.live")

} // namespace

LiveState::Batch::~Batch()
{
    if (--m_live.m_batches > 0)
        return;
    if (std::exchange(m_live.m_changeHeld, false))
        emit m_live.changed();
    if (std::exchange(m_live.m_slideHeld, false))
        emit m_live.slideWentLive();
}

void LiveState::noteHistory()
{
    const Layers now = clearedLayers();
    m_history.text += now.text && !m_noted.text;
    m_history.background += now.background && !m_noted.background;
    m_history.lowerThird += now.lowerThird && !m_noted.lowerThird;
    m_history.item += itemId() != m_notedItem;
    m_noted = now;
    m_notedItem = itemId();
}

void LiveState::sendChanged()
{
    noteHistory();
    if (m_batches > 0)
        m_changeHeld = true;
    else
        emit changed();
}

void LiveState::sendSlideWentLive()
{
    m_historyAtSlide = m_history;
    if (m_batches > 0)
        m_slideHeld = true;
    else
        emit slideWentLive();
}

void LiveState::sendSlide(bool another)
{
    const std::optional<Macro> macro = another && !m_inSlideMacro ? slideMacro() : std::nullopt;
    if (!macro) {
        sendChanged();
        sendSlideWentLive();
        return;
    }
    bool did = false;
    {
        const Batch batch(*this);
        sendChanged();
        sendSlideWentLive();
        // This ends before the batch does, so whatever hears of the change can take a slide live as usual.
        const QScopedValueRollback running(m_inSlideMacro, true);
        did = std::ranges::any_of(runMacro(*this, *macro), &StepRun::did);
    }
    qCInfo(lcLive).noquote() << QStringLiteral("the slide ran the macro \"%1\"%2")
                                    .arg(macro->name, did ? QString() : QStringLiteral(" (nothing to do)"));
    emit slideMacroRan(braceless(macro->id), did);
}

std::optional<Macro> LiveState::slideMacro() const
{
    const SongSlide *s = currentSlide();
    if (!s || !m_live.source)
        return std::nullopt;
    const auto chosen = overrides::slideMacro(m_live.source->overrides, visualis::slideKey(s->groupId, s->indexInGroup));
    return chosen ? macro(chosen->id) : std::nullopt;
}

std::optional<Macro> LiveState::macro(const QUuid &id) const
{
    const auto found = std::ranges::find(m_macros, id, &Macro::id);
    return found == m_macros.cend() ? std::nullopt : std::optional(*found);
}

} // namespace visualis

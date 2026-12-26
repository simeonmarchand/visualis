#include "live/textscroll.h"

#include "live/livestate.h"
#include "output/outputcontroller.h"
#include "output/regionlayout.h"
#include "output/scrollline.h"

#include <QQmlEngine>

#include <algorithm>
#include <cmath>

using namespace visualis;

double ScrollPass::phaseAt(double awakeMs) const
{
    return ms > 0 ? std::fmod(std::max(0.0, awakeMs - startedAt), ms) / ms : 0;
}

TextScroll::TextScroll(LiveState *live, QObject *parent)
    : QObject(parent), m_live(live), m_output(measuringSize(16.0 / 9.0))
{
    connect(live, &LiveState::changed, this, &TextScroll::follow);
    follow();
}

TextScroll *TextScroll::create(QQmlEngine *qml, QJSEngine *)
{
    auto *scroll = new TextScroll(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
    auto *outputs = qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    const auto follow = [scroll, outputs] { scroll->setOutputAspect(outputs->audienceAspect()); };
    connect(outputs, &OutputController::placementChanged, scroll, follow);
    follow();
    return scroll;
}

void TextScroll::setOutputAspect(qreal aspect)
{
    const QSize output = measuringSize(aspect);
    if (output.isEmpty() || output == m_output)
        return;
    m_output = output;
    follow();
    emit outputChanged();
}

QVariantMap TextScroll::passes(const QString &layer)
{
    follow();
    QVariantMap passes;
    const Layer &asked = layer == QLatin1String("lowerThird") ? m_lowerThird : m_content;
    for (auto it = asked.cbegin(); it != asked.cend(); ++it)
        passes.insert(it.key(), QVariant::fromValue(it->pass));
    return passes;
}

double TextScroll::steer(double elapsed, double offset) const
{
    constexpr double kJumpMs = 100;
    constexpr double kShare = 0.02;   // of the gap, in each frame
    const double behind = now() - (elapsed + offset);
    return offset + (std::abs(behind) > kJumpMs ? behind : behind * kShare);
}

void TextScroll::follow()
{
    if (!m_live)
        return;
    followLayer(m_content, m_live->content(), m_live->textCleared());
    followLayer(m_lowerThird, m_live->lowerThird(), m_live->lowerThirdCleared());
}

void TextScroll::followLayer(Layer &layer, const Content &content, bool cleared)
{
    const QSize output = measuringSize(content.shape, m_output);
    Layer moving;
    for (auto it = content.regions.cbegin(); !cleared && it != content.regions.cend(); ++it) {
        if (!it->scrolls())
            continue;
        const auto known = layer.constFind(it.key());
        const bool sameText = known != layer.cend() && known->region.text == it->text;
        if (sameText && known->region == *it && known->output == output) {
            moving.insert(it.key(), *known);
            continue;
        }
        const double ms = scrollPassMs(*it, output);
        const double phase = sameText ? known->pass.phaseAt(now()) : 0;
        moving.insert(it.key(), {*it, output, {now() - phase * ms, ms}});
    }
    layer = moving;
}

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
    for (auto it = asked.moving.cbegin(); it != asked.moving.cend(); ++it)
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
    QMap<QString, QString> texts;
    if (!cleared) {
        for (auto it = content.regions.cbegin(); it != content.regions.cend(); ++it) {
            if (!it->text.isEmpty())
                texts.insert(it.key(), it->text);
        }
    }
    if (texts != layer.texts)
        layer = {texts, {}};   // every region starts again
    if (texts.isEmpty())
        return;

    for (auto it = content.regions.cbegin(); it != content.regions.cend(); ++it) {
        if (!textScrolls(*it)) {
            layer.moving.remove(it.key());
            continue;
        }
        const auto known = layer.moving.constFind(it.key());
        if (known != layer.moving.cend() && known->region == *it && known->output == m_output)
            continue;
        const double ms = scrollPassMs(*it, m_output);
        const double phase = known != layer.moving.cend() ? known->pass.phaseAt(now()) : 0;
        layer.moving.insert(it.key(), {*it, m_output, {now() - phase * ms, ms}});
    }
}

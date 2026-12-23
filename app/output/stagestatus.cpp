#include "output/stagestatus.h"

#include "live/livestate.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"
#include "output/testpattern.h"

#include <QQmlEngine>

using namespace visualis;

StageStatus::StageStatus(StageLayout *layout, OutputController *outputs, StageMessageState *message,
                         TestPattern *pattern, QObject *parent)
    : QObject(parent)
    , m_layout(layout)
    , m_outputs(outputs)
    , m_message(message)
    , m_pattern(pattern)
{
    connect(layout, &StageLayout::changed, this, &StageStatus::changed);
    connect(outputs, &OutputController::placementChanged, this, &StageStatus::changed);
    connect(outputs, &OutputController::turnedOffChanged, this, &StageStatus::changed);
    connect(message, &StageMessageState::changed, this, &StageStatus::changed);
    connect(pattern, &TestPattern::changed, this, &StageStatus::changed);
}

StageStatus *StageStatus::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageStatus(qml->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout"),
                           qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"),
                           qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState")->stageMessage(),
                           qml->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern"));
}

QString StageStatus::messageProblem() const
{
    return problem(m_layout && m_layout->showsMessages(), tr("no Message box"));
}

QString StageStatus::timerProblem() const
{
    return problem(timerHasBox(), tr("no Timer box"));
}

bool StageStatus::timerHasBox() const
{
    if (!m_layout)
        return false;
    return m_layout->shows(RegionSource::Timer)
           || (m_layout->showsMessages() && m_message && showsStageTimer(m_message->text()));
}

QString StageStatus::problem(bool hasBox, const QString &noBox) const
{
    const QString stage = QStringLiteral("stage");
    if (!hasBox)
        return noBox;
    if (!m_outputs || m_outputs->turnedOff().contains(stage))
        return tr("the stage output is off");
    if (!m_outputs->onDisplay().contains(stage))
        return tr("no stage display");
    if (m_pattern && m_pattern->covers(stage))
        return tr("a test pattern is up");
    return {};
}

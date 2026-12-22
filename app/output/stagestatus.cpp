#include "output/stagestatus.h"

#include "output/outputcontroller.h"
#include "output/stagelayout.h"

#include <QQmlEngine>

StageStatus::StageStatus(StageLayout *layout, OutputController *outputs, QObject *parent)
    : QObject(parent)
    , m_layout(layout)
    , m_outputs(outputs)
{
    connect(layout, &StageLayout::changed, this, &StageStatus::changed);
    connect(outputs, &OutputController::placementChanged, this, &StageStatus::changed);
    connect(outputs, &OutputController::turnedOffChanged, this, &StageStatus::changed);
}

StageStatus *StageStatus::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageStatus(qml->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout"),
                                  qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"));
}

QString StageStatus::messageProblem() const
{
    return problem(visualis::RegionSource::Message, tr("no Message box"));
}

QString StageStatus::timerProblem() const
{
    return problem(visualis::RegionSource::Timer, tr("no Timer box"));
}

QString StageStatus::problem(visualis::RegionSource source, const QString &noBox) const
{
    const QString stage = QStringLiteral("stage");
    if (!m_layout || !m_layout->shows(source))
        return noBox;
    if (!m_outputs || m_outputs->turnedOff().contains(stage))
        return tr("the stage output is off");
    if (!m_outputs->onDisplay().contains(stage))
        return tr("no stage display");
    return {};
}

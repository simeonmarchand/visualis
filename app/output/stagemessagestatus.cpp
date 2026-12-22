#include "output/stagemessagestatus.h"

#include "output/outputcontroller.h"
#include "output/stagelayout.h"

#include <QQmlEngine>

StageMessageStatus::StageMessageStatus(StageLayout *layout, OutputController *outputs, QObject *parent)
    : QObject(parent)
    , m_layout(layout)
    , m_outputs(outputs)
{
    connect(layout, &StageLayout::changed, this, &StageMessageStatus::changed);
    connect(outputs, &OutputController::placementChanged, this, &StageMessageStatus::changed);
    connect(outputs, &OutputController::turnedOffChanged, this, &StageMessageStatus::changed);
}

StageMessageStatus *StageMessageStatus::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageMessageStatus(qml->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout"),
                                  qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"));
}

QString StageMessageStatus::problem() const
{
    const QString stage = QStringLiteral("stage");
    if (!m_layout || !m_layout->showsMessages())
        return tr("no Message box");
    if (!m_outputs || m_outputs->turnedOff().contains(stage))
        return tr("the stage output is off");
    if (!m_outputs->onDisplay().contains(stage))
        return tr("no stage display");
    return {};
}

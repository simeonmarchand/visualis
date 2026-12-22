#pragma once

#include "template/template.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class OutputController;
class QJSEngine;
class QQmlEngine;
class StageLayout;

// Whether a stage message (#373) or the stage timer (#372) that's up reaches the people on stage.
// The rail's lists and strips all read this, so they always agree.
class StageStatus : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Why the stage doesn't show messages, or timers, worded to follow "Not on stage: ". Empty when
    // it does.
    Q_PROPERTY(QString messageProblem READ messageProblem NOTIFY changed)
    Q_PROPERTY(QString timerProblem READ timerProblem NOTIFY changed)

public:
    StageStatus(StageLayout *layout, OutputController *outputs, QObject *parent = nullptr);
    static StageStatus *create(QQmlEngine *qml, QJSEngine *);

    QString messageProblem() const;
    QString timerProblem() const;

signals:
    void changed();

private:
    QString problem(visualis::RegionSource source, const QString &noBox) const;

    QPointer<StageLayout> m_layout;
    QPointer<OutputController> m_outputs;
};

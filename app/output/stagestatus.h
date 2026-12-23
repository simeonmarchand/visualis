#pragma once

#include "live/stagemessagestate.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class OutputController;
class QJSEngine;
class QQmlEngine;
class StageLayout;
class TestPattern;

// Whether the people on stage can see the stage message (#373) or stage timer (#372) that's up.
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
    // Whether the stage layout has a box that shows the timer. That is a Timer box, or a Message box
    // while the message that's up has {timer} in its text.
    Q_PROPERTY(bool timerHasBox READ timerHasBox NOTIFY changed)

public:
    StageStatus(StageLayout *layout, OutputController *outputs, visualis::StageMessageState *message,
                TestPattern *pattern, QObject *parent = nullptr);
    static StageStatus *create(QQmlEngine *qml, QJSEngine *);

    QString messageProblem() const;
    QString timerProblem() const;
    bool timerHasBox() const;

signals:
    void changed();

private:
    // Why the stage shows nothing from the layout, or `noBox` when the layout has no box for it.
    QString problem(bool hasBox, const QString &noBox) const;

    QPointer<StageLayout> m_layout;
    QPointer<OutputController> m_outputs;
    QPointer<visualis::StageMessageState> m_message;
    QPointer<TestPattern> m_pattern;
};

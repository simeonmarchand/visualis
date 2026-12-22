#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class OutputController;
class QJSEngine;
class QQmlEngine;
class StageLayout;

// Whether a stage message that's up (#373) reaches the people on stage. The rail's list and strip
// both read this, so they always agree.
class StageMessageStatus : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Why the stage doesn't show messages, worded to follow "Not on stage: ". Empty when it does.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    StageMessageStatus(StageLayout *layout, OutputController *outputs, QObject *parent = nullptr);
    static StageMessageStatus *create(QQmlEngine *qml, QJSEngine *);

    QString problem() const;

signals:
    void changed();

private:
    QPointer<StageLayout> m_layout;
    QPointer<OutputController> m_outputs;
};

#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

// What the mark on the live slide says (#577): LIVE while the audience sees the slide, else why they
// don't. Every tile, row and item header reads it here, so they always agree. Which slide gets the
// mark isn't decided here.
class LiveMark : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(State state READ state NOTIFY changed)
    // The word for `state`, such as "CLEARED".
    Q_PROPERTY(QString text READ text NOTIFY changed)

public:
    enum State { Live, Cleared, Black, Logo };
    Q_ENUM(State)

    explicit LiveMark(visualis::LiveState *live, QObject *parent = nullptr);
    static LiveMark *create(QQmlEngine *qml, QJSEngine *);

    State state() const { return m_state; }
    QString text() const;

signals:
    void changed();

private:
    void update();

    QPointer<visualis::LiveState> m_live;
    State m_state = Live;
};

// Whether any of the layer's boxes has text. An empty box draws nothing.
bool hasText(const visualis::Content &layer);

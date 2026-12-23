#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

// The templates that draw the live slide (#578), for Theme mode's "Used on screen now". An edit to
// one of them reaches the audience. LiveMark says whether the audience sees the slide.
//
// Text or a background still showing from an earlier item doesn't count. The live state doesn't
// record its template, and an edit to that template doesn't change what is showing.
class LiveTemplates : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The template ids, without braces. Empty when no slide is live, or when the live slide is a media
    // item's, which draws no boxes.
    Q_PROPERTY(QStringList ids READ ids NOTIFY changed)

public:
    explicit LiveTemplates(visualis::LiveState *live, QObject *parent = nullptr);
    static LiveTemplates *create(QQmlEngine *qml, QJSEngine *);

    QStringList ids() const { return m_ids; }

signals:
    void changed();

private:
    void update();

    QPointer<visualis::LiveState> m_live;
    QStringList m_ids;
};

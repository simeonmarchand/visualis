#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

// The templates that draw the live slide (#578), for Theme mode's "Used on screen now". LiveMark
// says whether the audience sees the slide.
//
// Text or a background still showing from an earlier item doesn't count. The live state doesn't
// record its template, and an edit to that template doesn't change what is showing.
class LiveTemplates : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The template ids, without braces, with the slide's own template first. Empty when no slide is live,
    // or when the live slide is a media item's, which draws no boxes.
    Q_PROPERTY(QStringList ids READ ids NOTIFY changed)
    // Whether an edit to one of them changes the live slide at once. A library song's slide always changes.
    // A service item's slide changes only while the item is in the running service. A looked-up passage, an
    // item removed from its service and a service item held back (LiveState::heldBack) stay as they are
    // until something else goes live. False when `ids` is empty.
    Q_PROPERTY(bool editsReachLive READ editsReachLive NOTIFY changed)
    // The one of `ids` whose own background the live slide's item shows, or would show if it had one. ""
    // if there is none: a lower third and a presentation don't use a template's background, a reference
    // template gives only its reference box, and a background set on the item, slide, group or song is
    // used first. LiveState changes the background only when a slide goes live.
    Q_PROPERTY(QString backgroundId READ backgroundId NOTIFY changed)

public:
    explicit LiveTemplates(visualis::LiveState *live, QObject *parent = nullptr);
    static LiveTemplates *create(QQmlEngine *qml, QJSEngine *);

    QStringList ids() const { return m_ids; }
    bool editsReachLive() const { return m_editsReachLive; }
    QString backgroundId() const { return m_backgroundId; }

signals:
    void changed();

private:
    void update();

    QPointer<visualis::LiveState> m_live;
    QStringList m_ids;
    bool m_editsReachLive = false;
    QString m_backgroundId;
};

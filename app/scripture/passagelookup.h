#pragma once

#include "live/liveitem.h"
#include "service/service.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class BibleLibrary;
class QQmlEngine;
class QJSEngine;
class ServiceList;
namespace visualis {
class LiveState;
}

// A passage looked up and taken live without adding it to a service (#416). It goes live as a
// reading that belongs to no service, expanded as ServiceList expands the service's readings,
// so the journal keeps it and its slides as for a reading, and Next stops at its end as for a
// library song. Show mode lists it while ServiceList's showSource is Passage.
class PassageLookup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {reference, query} per passage looked up, newest first: `reference` in display form
    // ("Romans 8:28–39"), `query` as typed. Saved, so a series read week to week is still
    // there; kMaxHistory at most, each passage once.
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    // Whether Show mode lists the passage looked up last, and its reference, slides (as
    // slideMaps has them, with the templates and Bibles as they are now) and the id it goes
    // live with, to compare with LiveState.itemId.
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QVariantList slides READ slides NOTIFY changed)
    Q_PROPERTY(QString itemId READ itemId NOTIFY changed)

public:
    static constexpr int kMaxHistory = 20;

    PassageLookup(ServiceList *services, visualis::LiveState *live, BibleLibrary *bibles, QObject *parent = nullptr);
    static PassageLookup *create(QQmlEngine *qml, QJSEngine *);

    // `reference` as typed, live from its first slide in the church's default translation,
    // kept in the history and listed in Show mode. False, with nothing changed and
    // ServiceList's report saying why, when it can't be read or has nothing to show.
    Q_INVOKABLE bool show(const QString &reference);
    // The passage listed, live at `slide`. False when none is listed or there's no such slide.
    Q_INVOKABLE bool goLive(int slide);
    // The passage listed into the open service as a reading, after the selected item.
    Q_INVOKABLE bool addToService();

    QVariantList history() const;
    bool shown() const;
    QString title() const;
    QVariantList slides() const;
    QString itemId() const;

signals:
    void historyChanged();
    void changed();

private:
    // The passage expanded and rendered now; an empty error when it can show.
    visualis::LiveItem render(const visualis::ServiceItem &item, QString *refusal = nullptr) const;
    void remember(const QString &reference, const QString &query);

    QPointer<ServiceList> m_services;
    QPointer<visualis::LiveState> m_live;
    visualis::ServiceItem m_item;   // the passage looked up last; a null id before the first
};

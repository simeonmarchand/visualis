#pragma once

#include "live/liveitem.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <optional>

class QQmlEngine;
class QJSEngine;
class ServiceList;
class SongLibrary;
namespace visualis {
class LiveState;
}

// A passage looked up and taken live without adding it to a service (#416). It goes live as a
// reading that belongs to no service (ServiceList::lookUp), so the journal keeps it and its
// slides as for a reading, and Next stops at its end as for a library song. Show mode lists
// it, as it lists a library song, until the operator picks a service item or a library song.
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
    // slideMaps has them) and the id it goes live with, to compare with LiveState.itemId.
    Q_PROPERTY(bool shown READ shown NOTIFY shownChanged)
    Q_PROPERTY(QString title READ title NOTIFY shownChanged)
    Q_PROPERTY(QVariantList slides READ slides NOTIFY shownChanged)
    Q_PROPERTY(QString itemId READ itemId NOTIFY shownChanged)

public:
    static constexpr int kMaxHistory = 20;

    PassageLookup(ServiceList *services, visualis::LiveState *live, SongLibrary *songs, QObject *parent = nullptr);
    static PassageLookup *create(QQmlEngine *qml, QJSEngine *);

    // `reference` as typed, live at `slide` in the church's default translation, kept in the
    // history and shown in Show mode. False, with what's live unchanged and ServiceList's
    // report saying why, when it can't be read or has no text to show.
    Q_INVOKABLE bool show(const QString &reference, int slide = 0);
    // The passage shown, live again at `slide`, as it was looked up. False when none is shown
    // or there's no such slide.
    Q_INVOKABLE bool goLive(int slide);
    // The passage shown into the open service as a reading, after the selected item.
    Q_INVOKABLE bool addToService();

    QVariantList history() const;
    bool shown() const { return m_shown.has_value(); }
    QString title() const;
    QVariantList slides() const;
    QString itemId() const;

signals:
    void historyChanged();
    void shownChanged();

private:
    void remember(const QString &reference, const QString &query);
    void hide();

    QPointer<ServiceList> m_services;
    QPointer<visualis::LiveState> m_live;
    std::optional<visualis::LiveItem> m_shown;
};

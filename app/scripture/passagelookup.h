#pragma once

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

class ServiceList;
class SongLibrary;
namespace visualis {
class LiveState;
}

// A passage looked up and taken live without adding it to a service (#416).
class PassageLookup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {reference, query} per passage looked up, newest first: `reference` in display form
    // ("Romans 8:28–39"), `query` as typed. Saved, so a series read week to week is still
    // there; kMaxHistory at most, each passage once.
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)

public:
    static constexpr int kMaxHistory = 20;

    PassageLookup(ServiceList *services, visualis::LiveState *live, SongLibrary *songs, QObject *parent = nullptr);
    static PassageLookup *create(QQmlEngine *qml, QJSEngine *);

    Q_INVOKABLE bool show(const QString &reference, int slide = 0);
    QVariantList history() const;

signals:
    void historyChanged();

private:
    void remember(const QString &reference, const QString &query);

    QPointer<ServiceList> m_services;
    QPointer<visualis::LiveState> m_live;
    QPointer<SongLibrary> m_songs;
};

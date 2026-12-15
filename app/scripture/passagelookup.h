#pragma once

#include <QObject>
#include <QPointer>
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

public:
    PassageLookup(ServiceList *services, visualis::LiveState *live, SongLibrary *songs, QObject *parent = nullptr);
    static PassageLookup *create(QQmlEngine *qml, QJSEngine *);

    Q_INVOKABLE bool show(const QString &reference, int slide = 0);

private:
    QPointer<ServiceList> m_services;
    QPointer<visualis::LiveState> m_live;
    QPointer<SongLibrary> m_songs;
};

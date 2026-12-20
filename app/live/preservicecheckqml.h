#pragma once

#include "live/preservicecheck.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class InputMappings;
class MidiInputs;
class OutputController;
class QJSEngine;
class QQmlEngine;
class ServiceList;

// The pre-service check (#354) for QML. It exposes the lines of core/live/preservicecheck.h for
// the displays, MIDI and the open service, and updates them when those change. The service menu's
// Pre-service check… lists the lines, and the service list shows when one is a problem.
class PreserviceCheck : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // [{heading, status, text}] in preserviceChecks' order. `heading` names the area, such as
    // "Displays", on its first line only, and is "" on the others. `status` is "ok", "warning",
    // "problem", "skipped" or "checking".
    Q_PROPERTY(QVariantList lines READ lines NOTIFY changed)
    Q_PROPERTY(int problems READ problems NOTIFY changed)
    // problemSummary, such as "2 problems found."
    Q_PROPERTY(QString summary READ summary NOTIFY changed)

public:
    PreserviceCheck(ServiceList *services, OutputController *outputs, MidiInputs *midi, InputMappings *mappings,
                    QObject *parent = nullptr);
    static PreserviceCheck *create(QQmlEngine *qml, QJSEngine *);

    QVariantList lines() const { return m_forQml; }
    int problems() const { return visualis::problemCount(m_lines); }
    QString summary() const { return visualis::problemSummary(m_lines); }

    // Checks the open service's media again. The other lines are always current.
    Q_INVOKABLE void run();

signals:
    void changed();

private:
    visualis::MidiCheck midiCheck() const;
    void update();

    QPointer<ServiceList> m_services;
    QPointer<OutputController> m_outputs;
    QPointer<MidiInputs> m_midi;
    QPointer<InputMappings> m_mappings;
    QList<visualis::CheckLine> m_lines;
    QVariantList m_forQml;   // m_lines as `lines` gives them, built once per change
};

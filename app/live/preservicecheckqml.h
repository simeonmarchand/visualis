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

// The pre-service check (#354) for QML: the lines of core/live/preservicecheck.h for the displays,
// MIDI and the open service, kept up to date as those change. The service menu's Pre-service
// check… lists them, and the service list says when one is a problem.
class PreserviceCheck : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // [{area, status, text}], displays first, then MIDI, media, scripture, decks and Planning
    // Center. `area` is its heading, such as "Displays"; `status` is "ok", "warning", "problem",
    // "skipped" or "checking".
    Q_PROPERTY(QVariantList lines READ linesForQml NOTIFY changed)
    Q_PROPERTY(int problems READ problems NOTIFY changed)

public:
    // Any source may be null; its lines then say they weren't checked.
    PreserviceCheck(ServiceList *services, OutputController *outputs, MidiInputs *midi, InputMappings *mappings,
                    QObject *parent = nullptr);
    static PreserviceCheck *create(QQmlEngine *qml, QJSEngine *);

    QList<visualis::CheckLine> lines() const { return m_lines; }
    int problems() const { return visualis::problemCount(m_lines); }

    // Checks the open service's media again; the rest is always current.
    Q_INVOKABLE void run();

signals:
    void changed();

private:
    QVariantList linesForQml() const;
    QList<visualis::CheckLine> midiLines() const;
    void update();

    QPointer<ServiceList> m_services;
    QPointer<OutputController> m_outputs;
    QPointer<MidiInputs> m_midi;
    QPointer<InputMappings> m_mappings;
    QList<visualis::CheckLine> m_lines;
};

#pragma once

#include "live/macro.h"

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

// Runs operator commands (core/live/commands.h) from QML: keys, buttons, and later MIDI all
// come through here, so each is logged once and its output latency measured.
class Commands : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit Commands(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE bool run(const QString &name, const QVariant &arg = {});
    // Runs a command that a cue from outside the operator window asked for, such as a MIDI
    // message (#381). `origin` describes the cue. A cue with nothing to do, such as an item the
    // service doesn't have, logs a warning, since no one saw it fail.
    bool runCue(const QString &origin, const QString &name, const QVariant &arg);

    // Logs a macro that a slide ran as it went live (#604), with its steps, as a macro the operator runs is logged.
    void logSlideMacro(const QString &macroId, bool did, const QList<visualis::StepRun> &steps);

private:
    bool runFrom(const QString &origin, const QString &name, const QVariant &arg);
    // Returns the lines that the log gets for a command that ran, with a line for each step of a macro.
    QStringList logLines(const QString &origin, const QString &name, const QVariant &arg, bool did,
                         const QList<visualis::StepRun> &steps) const;
};

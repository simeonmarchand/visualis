#pragma once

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
    // message (#381). `origin` says what the cue was. A cue with nothing to do, such as an item the
    // service doesn't have, is logged as a warning, since no one saw it fail.
    bool runCue(const QString &origin, const QString &name, const QVariant &arg);

private:
    bool runFrom(const QString &origin, const QString &name, const QVariant &arg);
};

#pragma once

#include "midi/midimessage.h"

#include <QList>
#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

Q_DECLARE_LOGGING_CATEGORY(lcMidi)

// A MIDI input Visualis can listen to: a source such as Playback, a USB interface or an IAC bus,
// or Visualis's own virtual destination that other apps send to by name.
struct MidiInputInfo
{
    // Stays the same when the input goes away and comes back, even under a new CoreMIDI
    // endpoint (Playback restarting), so a saved choice still finds it.
    QString key;
    QString name;
    // Listened to before the operator has picked any inputs.
    bool defaultOn = false;
};
Q_DECLARE_METATYPE(MidiInputInfo)

// Where MIDI comes from (#380): CoreMIDI on macOS (midibackend_mac.mm), a stub elsewhere
// (midibackend_other.cpp), a fake in tests. MidiInputs decides what to listen to; a backend only
// lists inputs, connects the ones it's told to, and passes their messages on.
class MidiBackend : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // Starts listing inputs and returns at once: the list comes with inputsChanged, or the reason
    // MIDI can't be used with unavailable.
    virtual void start() = 0;
    // Listens to exactly the inputs with these keys from now on. A connection is to the endpoint
    // listed now: an input that went away and came back is connected again only by calling this
    // after the inputsChanged that lists it.
    virtual void listenTo(const QStringList &keys) = 0;

signals:
    // Every input present now, each time the MIDI setup changes.
    void inputsChanged(const QList<MidiInputInfo> &inputs);
    // A message from a connected input, stamped on arrival. May be emitted on another thread.
    void messageReceived(const visualis::MidiMessage &message);
    // Why MIDI can't be used here, for the operator.
    void unavailable(const QString &reason);
};

// CoreMIDI on macOS; elsewhere a backend that reports MIDI isn't available yet.
std::unique_ptr<MidiBackend> createPlatformMidiBackend();

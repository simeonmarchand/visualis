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
    // endpoint, as when Playback restarts, so a saved pick still matches it.
    QString key;
    QString name;
    // Listened to before the operator has chosen any inputs.
    bool defaultOn = false;
};
Q_DECLARE_METATYPE(MidiInputInfo)

// Where MIDI comes from (#380): CoreMIDI on macOS (midibackend_mac.mm), a stub elsewhere
// (midibackend_other.cpp), a fake in tests. A backend lists the inputs present and passes on
// messages from all of them. MidiInputs keeps only the messages from inputs the operator chose.
// Each listing also connects inputs that came back, so MidiInputs doesn't reconnect anything.
class MidiBackend : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // Starts listing inputs and returns at once. inputsChanged then carries the list, or
    // unavailable carries the reason MIDI can't be used.
    virtual void start() = 0;
    // Whether this platform has a MIDI backend at all. A supported backend may still report
    // unavailable, as when CoreMIDI fails to start.
    virtual bool isSupported() const { return true; }

signals:
    // Every input present now, each time the MIDI setup changes.
    void inputsChanged(const QList<MidiInputInfo> &inputs);
    // A message from an input present now, stamped on arrival. May be emitted on another thread.
    void messageReceived(const visualis::MidiMessage &message);
    // Why MIDI can't be used here, worded for the operator.
    void unavailable(const QString &reason);
};

// CoreMIDI on macOS, with a virtual destination called `virtualName`; elsewhere a backend that
// reports MIDI isn't available yet. Tests name the destination so they can tell it apart from
// the destination of a running copy of Visualis.
std::unique_ptr<MidiBackend> createPlatformMidiBackend(const QString &virtualName = QStringLiteral("Visualis"));

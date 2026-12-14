#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QtGlobal>

namespace visualis {

// One MIDI 1.0 channel voice message as it arrived from a MIDI input (#380). The mapping table
// (#381), learn mode (#382) and cue log (#383) read these.
struct MidiMessage
{
    enum class Kind { NoteOff, NoteOn, PolyPressure, ControlChange, ProgramChange, ChannelPressure, PitchBend };

    Kind kind = Kind::NoteOn;
    int channel = 1;   // 1 to 16, as Playback and Ableton show it
    int data1 = 0;     // note, controller or program number
    int data2 = 0;     // velocity, value or pressure; 0 for a program change
    // Which input it came from: MidiInputInfo::key.
    QString input;
    // When it arrived, in std::chrono::steady_clock nanoseconds, stamped as the input received it
    // rather than when the GUI thread got to it.
    qint64 receivedNs = 0;

    friend bool operator==(const MidiMessage &, const MidiMessage &) = default;
};

// The channel voice messages in `count` Universal MIDI Packet words, the form CoreMIDI delivers
// with the MIDI 1.0 protocol. Everything else (clock, system, SysEx, MIDI 2.0 voice, utility) is
// skipped whole, and a message cut short at the end is dropped. A Note On with velocity 0 comes
// out as a Note Off, as MIDI 1.0 defines it. `input` and `receivedNs` are left for the caller.
QList<MidiMessage> parseUmpWords(const quint32 *words, qsizetype count);

} // namespace visualis

Q_DECLARE_METATYPE(visualis::MidiMessage)

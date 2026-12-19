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
    // The input it came from, as MidiInputInfo::key.
    QString input;
    // When it arrived, in std::chrono::steady_clock nanoseconds. The backend stamps it when the
    // input receives it, not when the GUI thread handles it.
    qint64 receivedNs = 0;

    friend bool operator==(const MidiMessage &, const MidiMessage &) = default;
};

// The channel voice messages in `count` Universal MIDI Packet words, the form CoreMIDI delivers
// with the MIDI 1.0 protocol. Other messages are skipped whole: clock, system, SysEx, MIDI 2.0
// voice and utility. A message cut short at the end is dropped. A Note On with velocity 0 comes
// out as a Note Off, as MIDI 1.0 defines it. The caller fills in `input` and `receivedNs`.
QList<MidiMessage> parseUmpWords(const quint32 *words, qsizetype count);

// The message as the operator reads it in the cue log (#383) and the app log, such as
// "Note On 60 (velocity 100), channel 3".
QString midiText(const MidiMessage &message);

} // namespace visualis

Q_DECLARE_METATYPE(visualis::MidiMessage)

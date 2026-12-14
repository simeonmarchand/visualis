#include "midi/midimessage.h"

namespace visualis {

namespace {

// The number of words in a Universal MIDI Packet, by its message type, which is the top 4 bits
// of the first word.
constexpr int kWordsForType[16] = {1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4};

} // namespace

QList<MidiMessage> parseUmpWords(const quint32 *words, qsizetype count)
{
    QList<MidiMessage> messages;
    for (qsizetype i = 0; i < count;) {
        const quint32 word = words[i];
        const int size = kWordsForType[word >> 28];
        if (size > count - i)
            break;
        i += size;
        if (word >> 28 != 0x2)   // only MIDI 1.0 channel voice
            continue;
        const int status = (word >> 16) & 0xFF;
        MidiMessage m;
        m.channel = (status & 0x0F) + 1;
        m.data1 = (word >> 8) & 0x7F;
        m.data2 = word & 0x7F;
        switch (status & 0xF0) {
        case 0x80: m.kind = MidiMessage::Kind::NoteOff; break;
        case 0x90: m.kind = m.data2 == 0 ? MidiMessage::Kind::NoteOff : MidiMessage::Kind::NoteOn; break;
        case 0xA0: m.kind = MidiMessage::Kind::PolyPressure; break;
        case 0xB0: m.kind = MidiMessage::Kind::ControlChange; break;
        case 0xC0: m.kind = MidiMessage::Kind::ProgramChange; m.data2 = 0; break;
        case 0xD0: m.kind = MidiMessage::Kind::ChannelPressure; m.data2 = 0; break;
        case 0xE0: m.kind = MidiMessage::Kind::PitchBend; break;
        default: continue;
        }
        messages.append(m);
    }
    return messages;
}

} // namespace visualis

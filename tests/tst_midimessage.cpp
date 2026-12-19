#include "midi/midimessage.h"

#include <QtTest>

#include <vector>

using namespace visualis;

namespace {

using Kind = MidiMessage::Kind;

QList<MidiMessage> parse(const std::vector<quint32> &words)
{
    return parseUmpWords(words.data(), qsizetype(words.size()));
}

MidiMessage message(Kind kind, int channel, int data1, int data2)
{
    MidiMessage m;
    m.kind = kind;
    m.channel = channel;
    m.data1 = data1;
    m.data2 = data2;
    return m;
}

} // namespace

// Tests reading MIDI in the form CoreMIDI delivers it (#380), as Universal MIDI Packet words with
// the MIDI 1.0 protocol.
class MidiMessageTest : public QObject
{
    Q_OBJECT

private slots:
    void noteOn()
    {
        // Type 2 (MIDI 1.0 voice), group 0, Note On channel 16, note 60, velocity 100.
        QCOMPARE(parse({0x209F3C64}), QList<MidiMessage>{message(Kind::NoteOn, 16, 60, 100)});
    }

    void eachChannelVoiceKind_data()
    {
        QTest::addColumn<quint32>("word");
        QTest::addColumn<MidiMessage>("expected");
        QTest::newRow("note off") << 0x20804000u << message(Kind::NoteOff, 1, 64, 0);
        QTest::newRow("poly pressure") << 0x20A1407Fu << message(Kind::PolyPressure, 2, 64, 127);
        QTest::newRow("control change") << 0x20B20740u << message(Kind::ControlChange, 3, 7, 64);
        // Playback and Ableton select service items with these (plan 5.8).
        QTest::newRow("program change") << 0x20C30500u << message(Kind::ProgramChange, 4, 5, 0);
        QTest::newRow("channel pressure") << 0x20D42000u << message(Kind::ChannelPressure, 5, 32, 0);
        QTest::newRow("pitch bend") << 0x20E50040u << message(Kind::PitchBend, 6, 0, 64);
        // In MIDI 1.0, a Note On with velocity 0 is a Note Off.
        QTest::newRow("note on, velocity 0") << 0x20903C00u << message(Kind::NoteOff, 1, 60, 0);
        // The group (bits 24-27) doesn't change the message.
        QTest::newRow("another group") << 0x23903C40u << message(Kind::NoteOn, 1, 60, 64);
    }
    void eachChannelVoiceKind()
    {
        QFETCH(quint32, word);
        QFETCH(MidiMessage, expected);
        QCOMPARE(parse({word}), QList<MidiMessage>{expected});
    }

    // Program change and channel pressure messages have one data byte. A sender that fills the
    // unused byte anyway doesn't change the message.
    void unusedDataByteIsIgnored()
    {
        QCOMPARE(parse({0x20C3057F}), QList<MidiMessage>{message(Kind::ProgramChange, 4, 5, 0)});
        QCOMPARE(parse({0x20D4207F}), QList<MidiMessage>{message(Kind::ChannelPressure, 5, 32, 0)});
    }

    // Ableton sends MIDI clock 24 times a beat when sync is on, and clock isn't a cue.
    void clockAndSystemMessagesAreSkipped()
    {
        const MidiMessage note = message(Kind::NoteOn, 1, 60, 64);
        QCOMPARE(parse({0x10F80000, 0x20903C40, 0x10FE0000}), QList<MidiMessage>{note});
    }

    // Each packet type has its own length. A 64-bit SysEx or MIDI 2.0 voice message whose second
    // word looks like a MIDI 1.0 note is skipped whole, and so are 128-bit messages.
    void longerMessagesAreSkippedWhole_data()
    {
        QTest::addColumn<std::vector<quint32>>("words");
        QTest::newRow("sysex7, 2 words") << std::vector<quint32>{0x30010000, 0x20903C40, 0x20913C40};
        QTest::newRow("MIDI 2.0 voice, 2 words") << std::vector<quint32>{0x40903C00, 0x20903C40, 0x20913C40};
        QTest::newRow("data, 4 words") << std::vector<quint32>{0x50000000, 0x20903C40, 0x20903C40, 0x20903C40, 0x20913C40};
        QTest::newRow("stream, 4 words") << std::vector<quint32>{0xF0000000, 0x20903C40, 0x20903C40, 0x20903C40, 0x20913C40};
        QTest::newRow("reserved type 0xB, 3 words") << std::vector<quint32>{0xB0000000, 0x20903C40, 0x20903C40, 0x20913C40};
        QTest::newRow("utility, 1 word") << std::vector<quint32>{0x00000000, 0x20913C40};
    }
    void longerMessagesAreSkippedWhole()
    {
        QFETCH(std::vector<quint32>, words);
        QCOMPARE(parse(words), QList<MidiMessage>{message(Kind::NoteOn, 2, 60, 64)});
    }

    // The parser drops a message that runs past the given words and reads nothing past them.
    void aMessageCutShortIsDropped()
    {
        QCOMPARE(parse({0x20903C40, 0x30010000}), QList<MidiMessage>{message(Kind::NoteOn, 1, 60, 64)});
        QCOMPARE(parse({0x50000000, 0x20903C40}), QList<MidiMessage>{});
    }

    // The cue log (#383) and the app log name each message the way Playback and Ableton show it.
    void midiTextNamesEachKind_data()
    {
        QTest::addColumn<MidiMessage>("message");
        QTest::addColumn<QString>("text");
        QTest::newRow("note on") << message(Kind::NoteOn, 3, 60, 100) << "Note On 60 (velocity 100), channel 3";
        QTest::newRow("note off") << message(Kind::NoteOff, 1, 60, 0) << "Note Off 60, channel 1";
        QTest::newRow("poly pressure") << message(Kind::PolyPressure, 2, 61, 40) << "Poly Pressure 61 = 40, channel 2";
        QTest::newRow("control change") << message(Kind::ControlChange, 16, 7, 127) << "Control Change 7 = 127, channel 16";
        QTest::newRow("program change") << message(Kind::ProgramChange, 9, 17, 0) << "Program Change 17, channel 9";
        QTest::newRow("channel pressure") << message(Kind::ChannelPressure, 4, 90, 0) << "Channel Pressure 90, channel 4";
        // Pitch bend carries 14 bits, least significant first. 8192 is the centre.
        QTest::newRow("pitch bend") << message(Kind::PitchBend, 5, 0, 64) << "Pitch Bend 8192, channel 5";
    }

    void midiTextNamesEachKind()
    {
        QFETCH(MidiMessage, message);
        QFETCH(QString, text);
        QCOMPARE(midiText(message), text);
    }

    void noWords()
    {
        QCOMPARE(parseUmpWords(nullptr, 0), QList<MidiMessage>{});
    }
};

QTEST_GUILESS_MAIN(MidiMessageTest)
#include "tst_midimessage.moc"

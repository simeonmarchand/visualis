#include "fakemidibackend.h"
#include "midi/midicuelog.h"
#include "midi/midiinputs.h"

#include <QDateTime>
#include <QSettings>
#include <QtTest>

#include <memory>

using namespace visualis;

namespace {

const MidiInputInfo kVirtual{"virtual", "Visualis", true};

MidiMessage noteOn(int note, const QString &input = kVirtual.key)
{
    MidiMessage m;
    m.kind = MidiMessage::Kind::NoteOn;
    m.data1 = note;
    m.data2 = 100;
    m.input = input;
    return m;
}

MidiMessage message(MidiMessage::Kind kind, int channel, int data1, int data2, const QString &input = kVirtual.key)
{
    MidiMessage m;
    m.kind = kind;
    m.channel = channel;
    m.data1 = data1;
    m.data2 = data2;
    m.input = input;
    return m;
}

QVariant roleData(const QAbstractItemModel &model, int row, const QByteArray &role)
{
    return model.data(model.index(row, 0), int(model.roleNames().key(role, -1)));
}

} // namespace

// The cue log (#383) lists what each MIDI message from the inputs in use did, newest
// first, so the operator can trace a missed cue after a service.
class MidiCueLogTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QSettings().clear();
        m_midi = std::make_unique<MidiInputs>(std::make_unique<FakeMidiBackend>(QList{kVirtual}));
        m_midi->start();
    }

    void anEntryHasTheTimeInputMessageAndResult()
    {
        MidiCueLog log(m_midi.get());
        const QString before = QTime::currentTime().toString("HH:mm:ss");
        log.add(noteOn(60), MidiCueLog::Outcome::Ran, "Next Slide");
        const QString after = QTime::currentTime().toString("HH:mm:ss");

        QCOMPARE(log.rowCount(), 1);
        const QString time = roleData(log, 0, "time").toString();
        QVERIFY2(time == before || time == after, qPrintable(time));
        QCOMPARE(roleData(log, 0, "input").toString(), "Visualis");
        QCOMPARE(roleData(log, 0, "message").toString(), "Note On 60 (velocity 100), channel 1");
        QCOMPARE(roleData(log, 0, "result").toString(), "Next Slide");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::Ran));
    }

    // This is the text that Copy and Copy All in Settings put on the clipboard (#573).
    void theTextOfTheLog()
    {
        MidiCueLog log(m_midi.get());
        QCOMPARE(log.allText(), QString());
        log.setClock([] { return QDateTime({2026, 12, 20}, {9, 30, 5}); });
        log.add(noteOn(60), MidiCueLog::Outcome::Ran, "Next Slide");
        log.add(noteOn(61), MidiCueLog::Outcome::NothingToDo, "Clear Text");
        const QString newest = "09:30:05\tVisualis\tNote On 61 (velocity 100), channel 1\tClear Text (nothing to do)";
        QCOMPARE(log.rowText(0), newest);
        QCOMPARE(log.allText(), newest + "\n09:30:05\tVisualis\tNote On 60 (velocity 100), channel 1\tNext Slide");
        QCOMPARE(log.rowText(2), QString());
    }

    // A cue's serial stays the same when later cues move its row, and no other cue has the same serial. The mark of an
    // open menu uses the serial.
    void aCueKeepsItsSerial()
    {
        MidiCueLog log(m_midi.get());
        log.add(noteOn(60), MidiCueLog::Outcome::Ran, "Next Slide");
        const QVariant first = roleData(log, 0, "serial");
        QVERIFY(first.isValid());
        log.add(noteOn(61), MidiCueLog::Outcome::Ran, "Clear Text");
        QCOMPARE(roleData(log, 1, "serial"), first);
        QVERIFY(roleData(log, 0, "serial") != first);
    }

    // A message from an input MidiInputs doesn't list shows the input's key.
    void anUnlistedInputShowsItsKey()
    {
        MidiCueLog log(m_midi.get());
        log.add(noteOn(60, "source:Gone"), MidiCueLog::Outcome::NoMapping, "No mapping");
        QCOMPARE(roleData(log, 0, "input").toString(), "source:Gone");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::NoMapping));
    }

    void theNewestIsFirst()
    {
        MidiCueLog log(m_midi.get());
        log.add(noteOn(1), MidiCueLog::Outcome::Ran, "Next Slide");
        log.add(noteOn(2), MidiCueLog::Outcome::NothingToDo, "Go to Item 9");
        log.add(noteOn(3), MidiCueLog::Outcome::Learn, "Learned for row 2");
        QCOMPARE(log.rowCount(), 3);
        QCOMPARE(roleData(log, 0, "result").toString(), "Learned for row 2");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::Learn));
        QCOMPARE(roleData(log, 1, "outcome").toInt(), int(MidiCueLog::Outcome::NothingToDo));
        // The log, not each caller, says that the command had nothing to do.
        QCOMPARE(roleData(log, 1, "result").toString(), "Go to Item 9 (nothing to do)");
        QCOMPARE(roleData(log, 2, "result").toString(), "Next Slide");
    }

    // The log is a bounded ring, so a long service or a stream of Control Changes can't grow it
    // without limit. The oldest entries go first.
    void theLogKeepsTheLatestEntries()
    {
        MidiCueLog log(m_midi.get());
        for (int i = 0; i < MidiCueLog::kCapacity + 5; ++i)
            log.add(noteOn(i % 128), MidiCueLog::Outcome::Ran, QString::number(i));
        QCOMPARE(log.rowCount(), MidiCueLog::kCapacity);
        QCOMPARE(roleData(log, 0, "result").toString(), QString::number(MidiCueLog::kCapacity + 4));
        QCOMPARE(roleData(log, MidiCueLog::kCapacity - 1, "result").toString(), "5");
    }

    // A stream that isn't cues, such as Control Change automation or pitch bend from Ableton on
    // the same port, adds to one counted entry instead of pushing the cues out of the log.
    void aStreamOfUnmappedMessagesIsCounted()
    {
        MidiCueLog log(m_midi.get());
        const QDateTime now = QDateTime::currentDateTime();
        log.setClock([&] { return now; });
        log.add(noteOn(60), MidiCueLog::Outcome::Ran, "Next Slide");
        for (int value = 0; value < 50; ++value) {
            log.add(message(MidiMessage::Kind::ControlChange, 1, 7, value), MidiCueLog::Outcome::NoMapping, "Unmapped");
            log.add(message(MidiMessage::Kind::ControlChange, 1, 10, value), MidiCueLog::Outcome::NoMapping, "Unmapped");
        }
        QCOMPARE(log.rowCount(), 2);
        QCOMPARE(roleData(log, 0, "message").toString(), "Control Change 10 = 49, channel 1");   // the latest
        QCOMPARE(roleData(log, 0, "result").toString(), "Unmapped (100 messages)");
        QCOMPARE(roleData(log, 1, "result").toString(), "Next Slide");

        // Another channel, kind or input starts a new entry, and so does any message that ran.
        log.add(message(MidiMessage::Kind::ControlChange, 2, 7, 1), MidiCueLog::Outcome::NoMapping, "Unmapped");
        log.add(message(MidiMessage::Kind::PitchBend, 2, 0, 64), MidiCueLog::Outcome::NoMapping, "Not a cue");
        log.add(message(MidiMessage::Kind::PitchBend, 2, 5, 64), MidiCueLog::Outcome::NoMapping, "Not a cue");
        log.add(message(MidiMessage::Kind::PitchBend, 2, 5, 64, "source:Other"), MidiCueLog::Outcome::NoMapping, "Not a cue");
        QCOMPARE(log.rowCount(), 5);
        QCOMPARE(roleData(log, 1, "result").toString(), "Not a cue (2 messages)");
        QCOMPARE(roleData(log, 2, "result").toString(), "Unmapped");

        // A message that ran breaks the run.
        log.add(message(MidiMessage::Kind::ControlChange, 3, 7, 1), MidiCueLog::Outcome::NoMapping, "Unmapped");
        log.add(message(MidiMessage::Kind::ControlChange, 3, 8, 127), MidiCueLog::Outcome::Ran, "Black");
        log.add(message(MidiMessage::Kind::ControlChange, 3, 7, 2), MidiCueLog::Outcome::NoMapping, "Unmapped");
        QCOMPARE(log.rowCount(), 8);
        QCOMPARE(roleData(log, 0, "result").toString(), "Unmapped");
        QCOMPARE(roleData(log, 1, "result").toString(), "Black");
        QCOMPARE(roleData(log, 2, "result").toString(), "Unmapped");
    }

    // Unmapped Control Change cues sent seconds or minutes apart are separate cues that each
    // keep their own entry, so their times stay in the log. Only a stream that keeps arriving,
    // within a second of the last message, is counted.
    void unmappedMessagesApartAreNotCounted()
    {
        MidiCueLog log(m_midi.get());
        QDateTime now = QDateTime::currentDateTime();
        log.setClock([&] { return now; });
        const auto cc = [](int number) { return message(MidiMessage::Kind::ControlChange, 1, number, 127); };
        log.add(cc(20), MidiCueLog::Outcome::NoMapping, "Unmapped");
        now = now.addSecs(7 * 60);
        log.add(cc(21), MidiCueLog::Outcome::NoMapping, "Unmapped");
        QCOMPARE(log.rowCount(), 2);

        // Each message within the second extends the run, however long it lasts.
        for (int i = 0; i < 5; ++i) {
            now = now.addMSecs(600);
            log.add(cc(22), MidiCueLog::Outcome::NoMapping, "Unmapped");
        }
        QCOMPARE(log.rowCount(), 2);
        QCOMPARE(roleData(log, 0, "result").toString(), "Unmapped (6 messages)");
        QCOMPARE(roleData(log, 0, "time").toString(), now.time().toString("HH:mm:ss"));
        now = now.addMSecs(1000);
        log.add(cc(23), MidiCueLog::Outcome::NoMapping, "Unmapped");
        QCOMPARE(log.rowCount(), 3);
    }

    // Learn mode skips streams too, such as aftertouch while the operator learns a row. Those
    // skips are counted like unmapped ones; what learn mode learned or refused never is.
    void messagesLearnSkippedAreCounted()
    {
        MidiCueLog log(m_midi.get());
        const QDateTime now = QDateTime::currentDateTime();
        log.setClock([&] { return now; });
        for (int i = 0; i < 3; ++i)
            log.add(message(MidiMessage::Kind::ChannelPressure, 1, 40 + i, 0), MidiCueLog::Outcome::LearnSkipped, "Learn skipped it");
        QCOMPARE(log.rowCount(), 1);
        QCOMPARE(roleData(log, 0, "result").toString(), "Learn skipped it (3 messages)");
        for (int i = 0; i < 2; ++i)
            log.add(message(MidiMessage::Kind::ControlChange, 1, 7, i), MidiCueLog::Outcome::Learn, "Learned for row 2");
        QCOMPARE(log.rowCount(), 3);
    }

    // Notes and program changes are cues, or the Note Offs after them, so each keeps its entry.
    void unmappedNotesAndProgramChangesAreNotCounted()
    {
        MidiCueLog log(m_midi.get());
        log.add(noteOn(61), MidiCueLog::Outcome::NoMapping, "Unmapped");
        log.add(noteOn(61), MidiCueLog::Outcome::NoMapping, "Unmapped");
        log.add(message(MidiMessage::Kind::NoteOff, 1, 61, 0), MidiCueLog::Outcome::NoMapping, "Not a cue");
        log.add(message(MidiMessage::Kind::NoteOff, 1, 61, 0), MidiCueLog::Outcome::NoMapping, "Not a cue");
        log.add(message(MidiMessage::Kind::ProgramChange, 1, 3, 0), MidiCueLog::Outcome::NoMapping, "Unmapped");
        log.add(message(MidiMessage::Kind::ProgramChange, 1, 3, 0), MidiCueLog::Outcome::NoMapping, "Unmapped");
        QCOMPARE(log.rowCount(), 6);
    }

private:
    std::unique_ptr<MidiInputs> m_midi;
};

QTEST_GUILESS_MAIN(MidiCueLogTest)
#include "tst_midicuelog.moc"

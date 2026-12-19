#include "fakemidibackend.h"
#include "midi/midicuelog.h"
#include "midi/midiinputs.h"

#include <QSettings>
#include <QSignalSpy>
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

QVariant roleData(const QAbstractItemModel &model, int row, const QByteArray &role)
{
    return model.data(model.index(row, 0), int(model.roleNames().key(role, -1)));
}

} // namespace

// The cue log and MIDI light (#383): what each MIDI message from the inputs in use did, newest
// first, so a missed cue can be traced after a service.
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
        QCOMPARE(roleData(log, 0, "outcome").toString(), "ran");
    }

    // A message from an input MidiInputs doesn't list shows the input's key.
    void anUnlistedInputShowsItsKey()
    {
        MidiCueLog log(m_midi.get());
        log.add(noteOn(60, "source:Gone"), MidiCueLog::Outcome::NoMapping, "No mapping");
        QCOMPARE(roleData(log, 0, "input").toString(), "source:Gone");
        QCOMPARE(roleData(log, 0, "outcome").toString(), "no_mapping");
    }

    void theNewestIsFirst()
    {
        MidiCueLog log(m_midi.get());
        log.add(noteOn(1), MidiCueLog::Outcome::Ran, "Next Slide");
        log.add(noteOn(2), MidiCueLog::Outcome::NothingToDo, "Go to Item 9 (nothing to do)");
        log.add(noteOn(3), MidiCueLog::Outcome::Learn, "Learned for row 2");
        QCOMPARE(log.rowCount(), 3);
        QCOMPARE(roleData(log, 0, "result").toString(), "Learned for row 2");
        QCOMPARE(roleData(log, 0, "outcome").toString(), "learn");
        QCOMPARE(roleData(log, 1, "outcome").toString(), "nothing_to_do");
        QCOMPARE(roleData(log, 2, "result").toString(), "Next Slide");
    }

    // The log is a bounded ring, so a long service or a stream of Control Changes can't grow it
    // without end. The oldest entries go first.
    void theLogKeepsTheLatestEntries()
    {
        MidiCueLog log(m_midi.get());
        for (int i = 0; i < MidiCueLog::kCapacity + 5; ++i)
            log.add(noteOn(i % 128), MidiCueLog::Outcome::Ran, QString::number(i));
        QCOMPARE(log.rowCount(), MidiCueLog::kCapacity);
        QCOMPARE(roleData(log, 0, "result").toString(), QString::number(MidiCueLog::kCapacity + 4));
        QCOMPARE(roleData(log, MidiCueLog::kCapacity - 1, "result").toString(), "5");
    }

    // The light comes on with each message and goes off on its own. A burst keeps it on, with
    // one change each way, so a stream of messages doesn't repaint the toolbar for each.
    void theLightFlashesWhenMessagesArrive()
    {
        MidiCueLog log(m_midi.get());
        QSignalSpy changed(&log, &MidiCueLog::activeChanged);
        QVERIFY(!log.active());
        for (int i = 0; i < 3; ++i)
            log.add(noteOn(i), MidiCueLog::Outcome::NoMapping, "No mapping");
        QVERIFY(log.active());
        QCOMPARE(changed.count(), 1);
        QTRY_VERIFY(!log.active());
        QCOMPARE(changed.count(), 2);
    }

private:
    std::unique_ptr<MidiInputs> m_midi;
};

QTEST_GUILESS_MAIN(MidiCueLogTest)
#include "tst_midicuelog.moc"

#include "fakemidibackend.h"
#include "midi/midiinputs.h"
#include "testsettings.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

#include <thread>

using namespace visualis;

namespace {

const MidiInputInfo kVirtual{"virtual", "Visualis", true};
const MidiInputInfo kIac{"source:IAC Driver Bus 1", "IAC Driver Bus 1", true};
const MidiInputInfo kUsb{"source:USB MIDI Interface", "USB MIDI Interface", false};
const MidiInputInfo kPlayback{"source:Playback", "Playback", false};

MidiInputs::Input row(const MidiInputInfo &info, bool chosen, bool present = true)
{
    return {info.key, info.name, chosen, present};
}

MidiMessage noteOn(int note)
{
    MidiMessage m;
    m.kind = MidiMessage::Kind::NoteOn;
    m.channel = 16;
    m.data1 = note;
    m.data2 = 100;
    return m;
}

// Sends a note from each of `inputs`, and returns the keys of the inputs whose notes `midi`
// passed on.
QSet<QString> heardFrom(MidiInputs &midi, FakeMidiBackend &backend, const QList<MidiInputInfo> &inputs)
{
    QSet<QString> heard;
    const QMetaObject::Connection c = QObject::connect(&midi, &MidiInputs::messageReceived,
                                                       [&](const MidiMessage &m) { heard.insert(m.input); });
    for (const MidiInputInfo &input : inputs)
        backend.send(input.key, noteOn(1));
    QObject::disconnect(c);
    return heard;
}

} // namespace

// Tests choosing MIDI inputs and listening to them through disconnects (#380), against a fake
// backend that behaves like the CoreMIDI one.
class MidiInputsTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    // Before any pick, Visualis listens to its virtual destination and the IAC bus, so a sender
    // set up for either works without any setup in Visualis.
    void startsOnTheVirtualDestinationAndIacBus()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac, kUsb});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        QVERIFY(midi.inputs().isEmpty());

        midi.start();
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kIac, true), row(kUsb, false)}));
        QCOMPARE(heardFrom(midi, *fake, {kVirtual, kIac, kUsb}), (QSet<QString>{kVirtual.key, kIac.key}));
        QVERIFY(midi.unavailableReason().isEmpty());
    }

    // A pick is saved on this computer and takes effect at once. The next start keeps it, even if
    // the inputs on by default are present again.
    void aPickIsListenedToAndSaved()
    {
        {
            auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac, kUsb});
            FakeMidiBackend *fake = backend.get();
            MidiInputs midi(std::move(backend));
            midi.start();
            QSignalSpy changed(&midi, &MidiInputs::inputsChanged);
            midi.setChosen(kUsb.key, true);
            midi.setChosen(kIac.key, false);
            QCOMPARE(changed.count(), 2);
            QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kIac, false), row(kUsb, true)}));
            QCOMPARE(heardFrom(midi, *fake, {kVirtual, kIac, kUsb}), (QSet<QString>{kVirtual.key, kUsb.key}));
        }

        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac, kUsb});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        midi.start();
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kIac, false), row(kUsb, true)}));
        QCOMPARE(heardFrom(midi, *fake, {kVirtual, kIac, kUsb}), (QSet<QString>{kVirtual.key, kUsb.key}));
    }

    // Turning off the virtual destination as well leaves no inputs listened to, and the next
    // start keeps that. An empty pick isn't the same as no pick.
    void anEmptyPickIsKept()
    {
        {
            MidiInputs midi(std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac}));
            midi.start();
            midi.setChosen(kVirtual.key, false);
            midi.setChosen(kIac.key, false);
        }
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        midi.start();
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, false), row(kIac, false)}));
        QVERIFY(heardFrom(midi, *fake, {kVirtual, kIac}).isEmpty());
    }

    // MIDI off (#384) is saved on this computer, so it stays off after a restart. Messages still
    // come through while it's off, so the cue log and learn mode see them.
    void midiOffIsSavedAndMessagesStillArrive()
    {
        {
            MidiInputs midi(std::make_unique<FakeMidiBackend>(QList{kVirtual}));
            QVERIFY(midi.enabled());
            QSignalSpy changed(&midi, &MidiInputs::enabledChanged);
            midi.setEnabled(false);
            midi.setEnabled(false);
            QCOMPARE(changed.count(), 1);
            QVERIFY(!midi.enabled());
        }
        {
            auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual});
            FakeMidiBackend *fake = backend.get();
            MidiInputs midi(std::move(backend));
            QVERIFY(!midi.enabled());
            midi.start();
            QCOMPARE(heardFrom(midi, *fake, {kVirtual}), QSet<QString>{kVirtual.key});
            midi.setEnabled(true);
        }
        MidiInputs midi(std::make_unique<FakeMidiBackend>(QList{kVirtual}));
        QVERIFY(midi.enabled());
    }

    // Cues run from each message from a chosen input. The message carries the time the backend
    // stamped on arrival, not the time the GUI thread handled it.
    void messagesArriveWithTheirArrivalTime()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        midi.start();

        fake->send(kIac.key, noteOn(60), 4242);
        fake->send(kVirtual.key, noteOn(61), 4243);
        QCOMPARE(received.count(), 2);
        MidiMessage expected = noteOn(60);
        expected.input = kIac.key;
        expected.receivedNs = 4242;
        QCOMPARE(received.at(0).at(0).value<MidiMessage>(), expected);
        QCOMPARE(received.at(1).at(0).value<MidiMessage>().input, kVirtual.key);
    }

    // CoreMIDI calls back on its own threads, and MidiInputs handles what it reports on this one.
    void whatTheBackendReportsOnItsThreadsIsHandledOnOurs()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        midi.start();
        QThread *handledOn = nullptr;
        connect(&midi, &MidiInputs::messageReceived, this, [&] { handledOn = QThread::currentThread(); });

        std::thread([&] {
            fake->plugIn(kIac);
            fake->send(kVirtual.key, noteOn(60));
        }).join();
        QTRY_COMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kIac, true)}));
        QTRY_COMPARE(handledOn, QThread::currentThread());
    }

    // MidiInputs drops a message that was already queued when the operator turned its input off.
    void anInputTurnedOffIsIgnoredAtOnce()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        midi.start();
        midi.setChosen(kIac.key, false);

        fake->sendAnyway(kIac.key, noteOn(60));
        fake->sendAnyway("source:Unknown", noteOn(60));
        QCOMPARE(received.count(), 0);
        fake->send(kVirtual.key, noteOn(60));
        QCOMPARE(received.count(), 1);
    }

    // The plan's Phase 6 acceptance test. After the operator unplugs the MIDI device or quits
    // Playback, plugging it back in or starting Playback again recovers without restarting the
    // app. The input stays listed while it's gone, so the operator can see what dropped out.
    void aChosenInputThatComesBackIsListenedToAgain_data()
    {
        QTest::addColumn<MidiInputInfo>("input");
        QTest::newRow("device unplugged") << kUsb;
        QTest::newRow("Playback restarted") << kPlayback;
    }
    void aChosenInputThatComesBackIsListenedToAgain()
    {
        QFETCH(MidiInputInfo, input);
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, input});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        midi.start();
        midi.setChosen(input.key, true);
        fake->send(input.key, noteOn(1));

        fake->unplug(input.key);
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(input, true, false)}));

        fake->plugIn(input);
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(input, true)}));
        fake->send(input.key, noteOn(3));
        QCOMPARE(received.count(), 2);
        QCOMPARE(received.at(1).at(0).value<MidiMessage>().data1, 3);
    }

    // A device chosen last time but not plugged in at startup shows under its saved name, and
    // Visualis listens to it once it's plugged in.
    void aPickedInputMissingAtStartIsListedAndConnectsWhenItAppears()
    {
        {
            MidiInputs midi(std::make_unique<FakeMidiBackend>(QList{kVirtual, kUsb}));
            midi.start();
            midi.setChosen(kUsb.key, true);
        }
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kIac});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        midi.start();
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kIac, false), row(kUsb, true, false)}));

        fake->plugIn(kUsb);
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kIac, false), row(kUsb, true)}));
        QCOMPARE(heardFrom(midi, *fake, {kUsb}), QSet<QString>{kUsb.key});

        // Turning off an input that's gone removes it from the list.
        fake->unplug(kUsb.key);
        midi.setChosen(kUsb.key, false);
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kIac, false)}));
    }

    // The MIDI light (#383) shows whether any chosen input is connected, so the operator sees
    // when Playback's input drops out during a service.
    void listeningMeansAChosenInputIsPresent()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kUsb});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        QVERIFY(!midi.listening());
        midi.start();
        QVERIFY(midi.listening());   // the virtual destination, on by default

        midi.setChosen(kVirtual.key, false);
        QVERIFY(!midi.listening());
        QSignalSpy changed(&midi, &MidiInputs::inputsChanged);
        midi.setChosen(kUsb.key, true);
        QVERIFY(midi.listening());
        QCOMPARE(changed.count(), 1);

        fake->unplug(kUsb.key);
        QVERIFY(!midi.listening());   // chosen but gone
        QCOMPARE(changed.count(), 2);
        fake->plugIn(kUsb);
        QVERIFY(midi.listening());
    }

    // The MIDI light (#383) comes on with each message from a chosen input and goes off on its
    // own. A burst keeps it on with one change each way, so a stream of messages doesn't repaint
    // the toolbar for each.
    void receivingFlashesForEachMessageFromAChosenInput()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kUsb});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        midi.start();
        QSignalSpy changed(&midi, &MidiInputs::receivingChanged);
        fake->send(kUsb.key, noteOn(1));   // not chosen
        QVERIFY(!midi.receiving());

        for (int note = 0; note < 3; ++note)
            fake->send(kVirtual.key, noteOn(note));
        QVERIFY(midi.receiving());
        QCOMPARE(changed.count(), 1);
        QTRY_VERIFY(!midi.receiving());
        QCOMPARE(changed.count(), 2);
    }

    // The cue log shows an input by name, even after it disconnects.
    void nameOfGivesTheInputsName()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kUsb});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        midi.start();
        midi.setChosen(kUsb.key, true);
        QCOMPARE(midi.nameOf(kUsb.key), kUsb.name);
        fake->unplug(kUsb.key);
        QCOMPARE(midi.nameOf(kUsb.key), kUsb.name);
        QCOMPARE(midi.nameOf("source:Unknown"), "source:Unknown");
    }

    // Two identical interfaces have the same name, so they can't be told apart across restarts.
    // Visualis treats them as one input and listens to both.
    void identicalInterfacesAreOneInput()
    {
        auto backend = std::make_unique<FakeMidiBackend>(QList{kVirtual, kUsb, kUsb});
        FakeMidiBackend *fake = backend.get();
        MidiInputs midi(std::move(backend));
        midi.start();
        midi.setChosen(kUsb.key, true);
        QCOMPARE(midi.inputs(), (QList{row(kVirtual, true), row(kUsb, true)}));
        QCOMPARE(heardFrom(midi, *fake, {kUsb}), QSet<QString>{kUsb.key});
    }

    // Where Visualis can't read MIDI, which is Linux and Windows for now, Settings says so
    // instead of showing an empty list.
    void saysWhenMidiIsUnavailable()
    {
        auto backend = std::make_unique<FakeMidiBackend>();
        backend->setUnavailable("MIDI isn't available on this platform yet.", false);
        MidiInputs midi(std::move(backend));
        QSignalSpy changed(&midi, &MidiInputs::inputsChanged);
        midi.start();
        QCOMPARE(midi.unavailableReason(), "MIDI isn't available on this platform yet.");
        QCOMPARE(changed.count(), 1);
        QVERIFY(midi.inputs().isEmpty());
        QVERIFY(!midi.supported());   // so the toolbar has no MIDI light
    }

    // MIDI that failed to start on a Mac is still supported, so the MIDI light stays and warns.
    void midiThatFailedToStartIsStillSupported()
    {
        auto backend = std::make_unique<FakeMidiBackend>();
        backend->setUnavailable("MIDI couldn't start (CoreMIDI error -50). Restart Visualis to try again.");
        MidiInputs midi(std::move(backend));
        QVERIFY(midi.supported());
        midi.start();
        QVERIFY(midi.supported());
        QVERIFY(!midi.unavailableReason().isEmpty());
        QVERIFY(!midi.listening());
    }
};

QTEST_GUILESS_MAIN(MidiInputsTest)
#include "tst_midiinputs.moc"

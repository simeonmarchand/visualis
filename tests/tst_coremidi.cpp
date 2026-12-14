#include "midi/midiinputs.h"

#include <QCoreApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

#include <chrono>
#include <optional>

#include <CoreMIDI/CoreMIDI.h>

using namespace visualis;

namespace {

qint64 steadyNowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Unique per run, so parallel test runs, and a copy of Visualis that's running, don't hear
// each other.
QString uniqueName(const QString &what)
{
    return QStringLiteral("Visualis test %1 %2").arg(what).arg(QCoreApplication::applicationPid());
}

// A sending app such as Playback: a virtual MIDI source with a name. Destroying it is the app
// quitting; a new one with the same name is it starting again, under a new endpoint.
class Sender
{
public:
    explicit Sender(const QString &name)
    {
        const CFStringRef cfName = name.toCFString();
        m_ok = MIDIClientCreateWithBlock(cfName, &m_client, nullptr) == noErr
            && MIDISourceCreateWithProtocol(m_client, cfName, kMIDIProtocol_1_0, &m_source) == noErr;
        CFRelease(cfName);
    }
    // Disposes the source, not the client: disposing a process's last client can stop the MIDI
    // server (see midibackend_mac.mm).
    ~Sender()
    {
        if (m_source)
            MIDIEndpointDispose(m_source);
    }
    bool ok() const { return m_ok; }

    void noteOn(int note) const
    {
        const UInt32 word = 0x20900000u | UInt32(note) << 8 | 100;   // Note On, channel 1
        MIDIEventList list;
        MIDIEventPacket *packet = MIDIEventListInit(&list, kMIDIProtocol_1_0);
        MIDIEventListAdd(&list, sizeof(list), packet, 0, 1, &word);
        MIDIReceivedEventList(m_source, &list);
    }

private:
    MIDIClientRef m_client = 0;
    MIDIEndpointRef m_source = 0;
    bool m_ok = false;
};

MIDIEndpointRef destinationNamed(const QString &wanted)
{
    for (ItemCount i = 0, count = MIDIGetNumberOfDestinations(); i < count; ++i) {
        const MIDIEndpointRef destination = MIDIGetDestination(i);
        CFStringRef name = nullptr;
        if (MIDIObjectGetStringProperty(destination, kMIDIPropertyName, &name) == noErr && name) {
            const bool match = QString::fromCFString(name) == wanted;
            CFRelease(name);
            if (match)
                return destination;
        }
    }
    return 0;
}

std::optional<MidiInputs::Input> find(const MidiInputs &midi, const QString &key)
{
    for (const MidiInputs::Input &input : midi.inputs())
        if (input.key == key)
            return input;
    return std::nullopt;
}

// The first message from the input `key` that `received` caught, if any.
std::optional<MidiMessage> firstFrom(const QSignalSpy &received, const QString &key)
{
    for (const QList<QVariant> &args : received)
        if (const auto m = args.first().value<MidiMessage>(); m.input == key)
            return m;
    return std::nullopt;
}

} // namespace

// The CoreMIDI backend against this Mac's real MIDI system (#380): senders that quit and start
// again are heard again with no restart (plan Phase 6 acceptance).
class CoreMidiTest : public QObject
{
    Q_OBJECT

private slots:
    // One backend for the whole run, as the app has, and the run's first CoreMIDI call, as in
    // the app: CoreMIDI delivers notifications on the run loop of a process's first MIDI call.
    void initTestCase()
    {
        QSettings().clear();
        m_midi = std::make_unique<MidiInputs>(createPlatformMidiBackend(m_destinationName));
        m_midi->start();
        // The virtual destination is always listed once CoreMIDI is up.
        QTRY_VERIFY2(find(*m_midi, "virtual") || !m_midi->unavailableReason().isEmpty(), "CoreMIDI never answered");
        QVERIFY2(m_midi->unavailableReason().isEmpty(), qPrintable(m_midi->unavailableReason()));
    }
    void cleanupTestCase() { m_midi.reset(); }

    void aSenderThatRestartsIsHeardAgain()
    {
        MidiInputs &midi = *m_midi;
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        const QString name = uniqueName("sender");
        const QString key = QStringLiteral("source:") + name;
        auto sender = std::make_unique<Sender>(name);
        QVERIFY(sender->ok());
        QTRY_VERIFY(find(midi, key));
        QVERIFY(!find(midi, key)->chosen);
        midi.setChosen(key, true);

        // A source is connected on the MIDI thread once it's listed, so this sends until heard.
        const qint64 before = steadyNowNs();
        QTRY_VERIFY((sender->noteOn(60), firstFrom(received, key)));
        const MidiMessage message = *firstFrom(received, key);
        QCOMPARE(message.kind, MidiMessage::Kind::NoteOn);
        QCOMPARE(message.data1, 60);
        QVERIFY(message.receivedNs >= before && message.receivedNs <= steadyNowNs());

        sender.reset();   // the app quits
        QTRY_VERIFY(find(midi, key) && !find(midi, key)->present);
        QVERIFY(find(midi, key)->chosen);

        sender = std::make_unique<Sender>(name);   // and starts again
        QVERIFY(sender->ok());
        QTRY_VERIFY(find(midi, key) && find(midi, key)->present);
        received.clear();
        QTRY_VERIFY((sender->noteOn(61), firstFrom(received, key)));
        QCOMPARE(firstFrom(received, key)->data1, 61);
    }

    // Two inputs that drop out in the same setup change, such as a two-port interface
    // unplugged, both come back.
    void twoSendersThatQuitTogetherAreBothHeardAgain()
    {
        MidiInputs &midi = *m_midi;
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        const QStringList names{uniqueName("port 1"), uniqueName("port 2")};
        std::vector<std::unique_ptr<Sender>> senders;
        for (const QString &name : names) {
            senders.push_back(std::make_unique<Sender>(name));
            QVERIFY(senders.back()->ok());
            QTRY_VERIFY(find(midi, "source:" + name));
            midi.setChosen("source:" + name, true);
        }

        senders.clear();
        for (const QString &name : names)
            QTRY_VERIFY(!find(midi, "source:" + name)->present);

        for (const QString &name : names)
            senders.push_back(std::make_unique<Sender>(name));
        for (int i = 0; i < 2; ++i) {
            const QString key = "source:" + names[i];
            QTRY_VERIFY(find(midi, key)->present);
            QTRY_VERIFY((senders[i]->noteOn(70 + i), firstFrom(received, key)));
            QCOMPARE(firstFrom(received, key)->data1, 70 + i);
        }
    }

    // Playback or Ableton can send straight to the Visualis destination, with no IAC bus.
    void appsCanSendToTheVisualisDestination()
    {
        MidiInputs &midi = *m_midi;
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        const MIDIEndpointRef ours = destinationNamed(m_destinationName);
        QVERIFY(ours);
        QVERIFY(find(midi, "virtual")->chosen);
        QCOMPARE(find(midi, "virtual")->name, m_destinationName);

        MIDIClientRef client = 0;
        MIDIPortRef port = 0;
        QCOMPARE(MIDIClientCreateWithBlock(CFSTR("Visualis test app"), &client, nullptr), noErr);
        QCOMPARE(MIDIOutputPortCreate(client, CFSTR("out"), &port), noErr);
        const UInt32 word = 0x20C10700;   // Program Change 7, channel 2
        MIDIEventList list;
        MIDIEventListAdd(&list, sizeof(list), MIDIEventListInit(&list, kMIDIProtocol_1_0), 0, 1, &word);
        QTRY_VERIFY((MIDISendEventList(port, ours, &list), firstFrom(received, "virtual")));
        MIDIPortDispose(port);

        const MidiMessage message = *firstFrom(received, "virtual");
        QCOMPARE(message.kind, MidiMessage::Kind::ProgramChange);
        QCOMPARE(message.channel, 2);
        QCOMPARE(message.data1, 7);
    }

private:
    const QString m_destinationName = uniqueName("destination");
    std::unique_ptr<MidiInputs> m_midi;
};

QTEST_GUILESS_MAIN(CoreMidiTest)
#include "tst_coremidi.moc"

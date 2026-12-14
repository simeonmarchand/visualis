#include "midi/midiinputs.h"

#include <QCoreApplication>
#include <QSet>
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
    ~Sender()
    {
        if (m_client)
            MIDIClientDispose(m_client);
    }
    bool ok() const { return m_ok; }
    void noteOn(int note) const { send(m_source, note); }

    static void send(MIDIEndpointRef source, int note)
    {
        const UInt32 word = 0x20900000u | UInt32(note) << 8 | 100;   // Note On, channel 1
        MIDIEventList list;
        MIDIEventPacket *packet = MIDIEventListInit(&list, kMIDIProtocol_1_0);
        MIDIEventListAdd(&list, sizeof(list), packet, 0, 1, &word);
        MIDIReceivedEventList(source, &list);
    }

private:
    MIDIClientRef m_client = 0;
    MIDIEndpointRef m_source = 0;
    bool m_ok = false;
};

// The MIDI destinations named Visualis: one per running copy of Visualis, and this test's.
QSet<MIDIEndpointRef> visualisDestinations()
{
    QSet<MIDIEndpointRef> found;
    for (ItemCount i = 0, count = MIDIGetNumberOfDestinations(); i < count; ++i) {
        const MIDIEndpointRef destination = MIDIGetDestination(i);
        CFStringRef name = nullptr;
        if (MIDIObjectGetStringProperty(destination, kMIDIPropertyName, &name) == noErr && name) {
            if (QString::fromCFString(name) == QStringLiteral("Visualis"))
                found.insert(destination);
            CFRelease(name);
        }
    }
    return found;
}

std::optional<MidiInputs::Input> find(const MidiInputs &midi, const QString &key)
{
    for (const MidiInputs::Input &input : midi.inputs())
        if (input.key == key)
            return input;
    return std::nullopt;
}

} // namespace

// The CoreMIDI backend against this Mac's real MIDI system (#380): a sender that quits and
// starts again is heard again with no restart (plan Phase 6 acceptance).
class CoreMidiTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    void aSenderThatRestartsIsHeardAgain()
    {
        MidiInputs midi(createPlatformMidiBackend());
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        midi.start();
        // The Visualis virtual destination is always listed once CoreMIDI is up.
        QTRY_VERIFY2(find(midi, "virtual") || !midi.unavailableReason().isEmpty(), "CoreMIDI never answered");
        QVERIFY2(midi.unavailableReason().isEmpty(), qPrintable(midi.unavailableReason()));

        // Unique per run, so parallel test runs don't hear each other.
        const QString name = QStringLiteral("Visualis test sender %1").arg(QCoreApplication::applicationPid());
        const QString key = QStringLiteral("source:") + name;
        auto sender = std::make_unique<Sender>(name);
        QVERIFY(sender->ok());
        QTRY_VERIFY(find(midi, key));
        QVERIFY(!find(midi, key)->chosen);
        midi.setChosen(key, true);

        // Connecting takes a trip to the MIDI thread, so this sends until it's heard.
        const qint64 before = steadyNowNs();
        QTRY_VERIFY((sender->noteOn(60), received.count() > 0));
        const auto message = received.first().first().value<MidiMessage>();
        QCOMPARE(message.input, key);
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
        QTRY_VERIFY((sender->noteOn(61), received.count() > 0));
        QCOMPARE(received.first().first().value<MidiMessage>().data1, 61);
    }

    // Playback or Ableton can send straight to "Visualis", with no IAC bus set up.
    void appsCanSendToTheVisualisDestination()
    {
        // Only the one this test creates: never send to a copy of Visualis that's running.
        const QSet<MIDIEndpointRef> others = visualisDestinations();
        MidiInputs midi(createPlatformMidiBackend());
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        midi.start();
        QTRY_VERIFY(visualisDestinations().size() == others.size() + 1);
        const MIDIEndpointRef ours = *(visualisDestinations() - others).cbegin();
        QTRY_VERIFY(find(midi, "virtual") && find(midi, "virtual")->chosen);

        MIDIClientRef client = 0;
        MIDIPortRef port = 0;
        QCOMPARE(MIDIClientCreateWithBlock(CFSTR("Visualis test app"), &client, nullptr), noErr);
        QCOMPARE(MIDIOutputPortCreate(client, CFSTR("out"), &port), noErr);
        const UInt32 word = 0x20C10700;   // Program Change 7, channel 2
        MIDIEventList list;
        MIDIEventListAdd(&list, sizeof(list), MIDIEventListInit(&list, kMIDIProtocol_1_0), 0, 1, &word);
        QTRY_VERIFY((MIDISendEventList(port, ours, &list), received.count() > 0));
        MIDIClientDispose(client);

        const auto message = received.first().first().value<MidiMessage>();
        QCOMPARE(message.input, "virtual");
        QCOMPARE(message.kind, MidiMessage::Kind::ProgramChange);
        QCOMPARE(message.channel, 2);
        QCOMPARE(message.data1, 7);
    }
};

QTEST_GUILESS_MAIN(CoreMidiTest)
#include "tst_coremidi.moc"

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
    // One backend for the whole run, as the app has: CoreMIDI ties a process's notifications to
    // the run loop of its first client.
    void initTestCase()
    {
        QSettings().clear();
        m_othersAtStart = visualisDestinations();
        m_midi = std::make_unique<MidiInputs>(createPlatformMidiBackend());
        m_midi->start();
        // The Visualis virtual destination is always listed once CoreMIDI is up.
        QTRY_VERIFY2(find(*m_midi, "virtual") || !m_midi->unavailableReason().isEmpty(), "CoreMIDI never answered");
        QVERIFY2(m_midi->unavailableReason().isEmpty(), qPrintable(m_midi->unavailableReason()));
    }
    void cleanupTestCase() { m_midi.reset(); }

    void aSenderThatRestartsIsHeardAgain()
    {
        MidiInputs &midi = *m_midi;
        QSignalSpy received(&midi, &MidiInputs::messageReceived);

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
        MidiInputs &midi = *m_midi;
        QSignalSpy received(&midi, &MidiInputs::messageReceived);
        // Only the one this test created: never send to a copy of Visualis that's running.
        QTRY_VERIFY(!(visualisDestinations() - m_othersAtStart).isEmpty());
        const MIDIEndpointRef ours = *(visualisDestinations() - m_othersAtStart).cbegin();
        QVERIFY(find(midi, "virtual")->chosen);

        MIDIClientRef client = 0;
        MIDIPortRef port = 0;
        QCOMPARE(MIDIClientCreateWithBlock(CFSTR("Visualis test app"), &client, nullptr), noErr);
        QCOMPARE(MIDIOutputPortCreate(client, CFSTR("out"), &port), noErr);
        const UInt32 word = 0x20C10700;   // Program Change 7, channel 2
        MIDIEventList list;
        MIDIEventListAdd(&list, sizeof(list), MIDIEventListInit(&list, kMIDIProtocol_1_0), 0, 1, &word);
        // Notes the last test sent while it waited may still arrive, so this looks for ours.
        const auto fromVirtual = [&]() -> std::optional<MidiMessage> {
            for (const QList<QVariant> &args : std::as_const(received))
                if (const auto m = args.first().value<MidiMessage>(); m.input == "virtual")
                    return m;
            return std::nullopt;
        };
        QTRY_VERIFY((MIDISendEventList(port, ours, &list), fromVirtual()));
        MIDIClientDispose(client);

        const MidiMessage message = *fromVirtual();
        QCOMPARE(message.kind, MidiMessage::Kind::ProgramChange);
        QCOMPARE(message.channel, 2);
        QCOMPARE(message.data1, 7);
    }

private:
    std::unique_ptr<MidiInputs> m_midi;
    QSet<MIDIEndpointRef> m_othersAtStart;
};

// CoreMIDI delivers a process's notifications on the run loop of its first MIDI call, here the
// main thread's. The app's main thread runs a CFRunLoop (Cocoa); a GUI-less test's runs one
// only with this set.
int main(int argc, char **argv)
{
    qputenv("QT_EVENT_DISPATCHER_CORE_FOUNDATION", "1");
    QCoreApplication app(argc, argv);
    CoreMidiTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_coremidi.moc"

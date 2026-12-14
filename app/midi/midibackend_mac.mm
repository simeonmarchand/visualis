#include "midibackend.h"

#include <QHash>
#include <QMutex>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>

// CoreMIDI, as the P2 spike used it (spikes/midi): the MIDI 1.0 protocol through Universal MIDI
// Packets, a virtual destination other apps send to by name, and every source re-listed and
// connected on each setup change.

namespace {

const QString kVirtualKey = QStringLiteral("virtual");
// Sources on the IAC Driver, the buses apps on this Mac use to send MIDI to each other.
const CFStringRef kIacDriver = CFSTR("com.apple.AppleMIDIIACDriver");

QString stringProperty(MIDIObjectRef object, CFStringRef property)
{
    CFStringRef value = nullptr;
    if (MIDIObjectGetStringProperty(object, property, &value) != noErr || !value)
        return {};
    const QString string = QString::fromCFString(value);
    CFRelease(value);
    return string;
}

QString sourceName(MIDIEndpointRef source)
{
    QString name = stringProperty(source, kMIDIPropertyDisplayName);
    if (name.isEmpty())
        name = stringProperty(source, kMIDIPropertyName);
    return name.isEmpty() ? QStringLiteral("Unnamed MIDI input") : name;
}

bool isOffline(MIDIEndpointRef source)
{
    SInt32 offline = 0;
    return MIDIObjectGetIntegerProperty(source, kMIDIPropertyOffline, &offline) == noErr && offline;
}

bool isIacBus(MIDIEndpointRef source)
{
    return stringProperty(source, kMIDIPropertyDriverOwner) == QString::fromCFString(kIacDriver);
}

qint64 steadyNowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class CoreMidiBackend;

// State that CoreMIDI's callbacks can reach: the backend, set to null when it's destroyed, and
// the key of each connected source. The read and notification blocks share it, so a block that
// runs during or after teardown sees a null backend rather than a deleted one.
struct Sink
{
    QMutex mutex;
    CoreMidiBackend *backend = nullptr;
    QHash<MIDIEndpointRef, QString> keys;
};

class CoreMidiBackend : public MidiBackend
{
public:
    explicit CoreMidiBackend(const QString &virtualName)
        : m_sink(std::make_shared<Sink>())
        , m_virtualName(virtualName)
    {
        m_sink->backend = this;
    }

    ~CoreMidiBackend() override
    {
        {
            QMutexLocker lock(&m_sink->mutex);
            m_sink->backend = nullptr;
        }
        CFRunLoopRef loop = nullptr;
        {
            QMutexLocker lock(&m_mutex);
            m_stopping = true;
            loop = m_loop;
        }
        if (loop) {
            CFRunLoopStop(loop);
            CFRunLoopWakeUp(loop);
        }
        if (m_thread.joinable())
            m_thread.join();
        if (m_loop)
            CFRelease(m_loop);
    }

    // CoreMIDI delivers a process's notifications on the run loop of its first MIDI call. So
    // nothing in Visualis calls CoreMIDI before this, and the MIDI thread makes the first call.
    void start() override
    {
        if (!m_thread.joinable())
            m_thread = std::thread([this] { run(); });
    }

    // Lists and connects the inputs again on the MIDI thread.
    void scheduleListing()
    {
        QMutexLocker lock(&m_mutex);
        if (m_loop && !m_stopping) {
            CFRunLoopPerformBlock(m_loop, kCFRunLoopDefaultMode, ^{ listInputs(); });
            CFRunLoopWakeUp(m_loop);
        }
    }

private:
    // The MIDI thread. CoreMIDI calls the client's notification block on a run loop, and
    // creating the client can block while the MIDI server starts. This thread does both, so the
    // GUI thread does neither.
    void run()
    {
        CFRunLoopRef loop = CFRunLoopGetCurrent();
        // A run loop with nothing to wait for returns at once; this gives it something to wait for.
        CFRunLoopTimerRef keepAlive = CFRunLoopTimerCreateWithHandler(nullptr, CFAbsoluteTimeGetCurrent() + 1e9, 1e9, 0, 0,
                                                                     ^(CFRunLoopTimerRef) {});
        CFRunLoopAddTimer(loop, keepAlive, kCFRunLoopDefaultMode);
        {
            QMutexLocker lock(&m_mutex);
            CFRetain(loop);
            m_loop = loop;
        }
        if (setUp()) {
            listInputs();
            while (!stopping())
                CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.0, false);
        }
        // This doesn't dispose of the client. Apple's docs say disposing of a process's last
        // client can let the MIDI server exit, and then every later MIDIClientCreate call in
        // this process fails.
        if (m_port)
            MIDIPortDispose(m_port);
        if (m_destination)
            MIDIEndpointDispose(m_destination);
        CFRunLoopTimerInvalidate(keepAlive);
        CFRelease(keepAlive);
    }

    bool stopping()
    {
        QMutexLocker lock(&m_mutex);
        return m_stopping;
    }

    // Runs on the MIDI thread. Returns false when MIDI can't be used, after reporting why.
    bool setUp()
    {
        std::shared_ptr<Sink> sink = m_sink;
        OSStatus err = MIDIClientCreateWithBlock(CFSTR("Visualis"), &m_client, ^(const MIDINotification *notification) {
            // CoreMIDI calls this on the run loop that was current when this process first
            // called CoreMIDI, which is the MIDI thread's run loop (see start()). The client
            // outlives the backend (see run()), so this reaches the backend through the sink.
            // Apple says not to rely on the setup-changed notification alone. Listing again is
            // cheap and gives the same result each time, so any of these notifications triggers it.
            switch (notification->messageID) {
            case kMIDIMsgSetupChanged:
            case kMIDIMsgObjectAdded:
            case kMIDIMsgObjectRemoved:
            case kMIDIMsgPropertyChanged:   // a source going offline, or renamed
                break;
            default:
                return;
            }
            QMutexLocker lock(&sink->mutex);
            if (sink->backend)
                sink->backend->scheduleListing();
        });
        if (err != noErr) {
            m_client = 0;
            qCWarning(lcMidi) << "MIDIClientCreate failed:" << err;
            emit unavailable(QStringLiteral("MIDI couldn't start (CoreMIDI error %1). Restart Visualis to try again.").arg(err));
            return false;
        }
        err = MIDIInputPortCreateWithProtocol(m_client, CFSTR("Visualis input"), kMIDIProtocol_1_0, &m_port,
                                              ^(const MIDIEventList *list, void *source) {
            deliver(*sink, list, MIDIEndpointRef(reinterpret_cast<uintptr_t>(source)));
        });
        if (err != noErr) {
            qCWarning(lcMidi) << "MIDIInputPortCreate failed:" << err;
            emit unavailable(QStringLiteral("MIDI couldn't start (CoreMIDI error %1). Restart Visualis to try again.").arg(err));
            return false;
        }
        const CFStringRef virtualName = m_virtualName.toCFString();
        err = MIDIDestinationCreateWithProtocol(m_client, virtualName, kMIDIProtocol_1_0, &m_destination,
                                                ^(const MIDIEventList *list, void *) {
            deliver(*sink, list, 0);
        });
        CFRelease(virtualName);
        // The sources still work without the virtual destination, so the backend leaves it out of
        // the list instead of failing.
        if (err != noErr) {
            m_destination = 0;
            qCWarning(lcMidi) << "MIDIDestinationCreate failed:" << err;
        }
        return true;
    }

    // Runs on the MIDI thread. Lists the inputs present now and connects every source among them.
    // This disconnects and forgets a source that went away, so when the source comes back, under
    // the same endpoint or a new one, this connects it again.
    void listInputs()
    {
        QList<MidiInputInfo> inputs;
        if (m_destination)
            inputs.append({kVirtualKey, m_virtualName, true});
        QHash<MIDIEndpointRef, QString> present;
        for (ItemCount i = 0, count = MIDIGetNumberOfSources(); i < count; ++i) {
            const MIDIEndpointRef source = MIDIGetSource(i);
            if (!source || isOffline(source))
                continue;
            const QString name = sourceName(source);
            const QString key = QStringLiteral("source:") + name;
            present.insert(source, key);
            inputs.append({key, name, isIacBus(source)});
        }

        const QList<MIDIEndpointRef> connected = m_connected.keys();
        for (const MIDIEndpointRef source : connected) {
            if (!present.contains(source)) {
                MIDIPortDisconnectSource(m_port, source);   // fails harmlessly for a source that's gone
                m_connected.remove(source);
            }
        }
        for (auto it = present.cbegin(); it != present.cend(); ++it) {
            if (m_connected.contains(it.key())) {
                m_connected[it.key()] = it.value();   // renamed
                continue;
            }
            const OSStatus err = MIDIPortConnectSource(m_port, it.key(), reinterpret_cast<void *>(uintptr_t(it.key())));
            if (err == noErr)
                m_connected.insert(it.key(), it.value());
            else
                qCWarning(lcMidi).noquote() << "Couldn't listen to MIDI input" << it.value() << "error" << err;
        }
        {
            QMutexLocker lock(&m_sink->mutex);
            m_sink->keys = m_connected;
        }
        emit inputsChanged(inputs);
    }

    // Runs on a CoreMIDI read thread. Stamps the messages with their arrival time and passes
    // them on. `source` is 0 for the virtual destination.
    static void deliver(Sink &sink, const MIDIEventList *list, MIDIEndpointRef source)
    {
        const qint64 now = steadyNowNs();
        QList<visualis::MidiMessage> messages;
        const MIDIEventPacket *packet = &list->packet[0];
        for (UInt32 i = 0; i < list->numPackets; ++i) {
            const UInt32 words = qMin<UInt32>(packet->wordCount, sizeof(packet->words) / sizeof(packet->words[0]));
            messages += visualis::parseUmpWords(packet->words, words);
            packet = MIDIEventPacketNext(packet);
        }
        if (messages.isEmpty())
            return;
        QMutexLocker lock(&sink.mutex);
        const QString key = source ? sink.keys.value(source) : kVirtualKey;
        if (!sink.backend || key.isEmpty())
            return;
        for (visualis::MidiMessage &message : messages) {
            message.input = key;
            message.receivedNs = now;
            emit sink.backend->messageReceived(message);
        }
    }

    const std::shared_ptr<Sink> m_sink;
    const QString m_virtualName;
    std::thread m_thread;

    // Shared with the GUI thread.
    QMutex m_mutex;
    CFRunLoopRef m_loop = nullptr;
    bool m_stopping = false;

    // Used only by the MIDI thread.
    MIDIClientRef m_client = 0;
    MIDIPortRef m_port = 0;
    MIDIEndpointRef m_destination = 0;
    // Each connected source's key.
    QHash<MIDIEndpointRef, QString> m_connected;
};

} // namespace

std::unique_ptr<MidiBackend> createPlatformMidiBackend(const QString &virtualName)
{
    return std::make_unique<CoreMidiBackend>(virtualName);
}

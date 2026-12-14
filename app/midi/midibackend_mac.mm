#include "midibackend.h"

#include <QHash>
#include <QMultiHash>
#include <QMutex>
#include <QSet>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>

// CoreMIDI, as the P2 spike used it (spikes/midi): the MIDI 1.0 protocol through Universal MIDI
// Packets, a virtual destination other apps send to by name, and every source re-listed on
// each setup change.

namespace {

const QString kVirtualKey = QStringLiteral("virtual");
// What Playback and Ableton show as the destination to send to.
const CFStringRef kVirtualName = CFSTR("Visualis");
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

// What CoreMIDI's callbacks reach: the backend, nulled when it's destroyed, and the key of each
// connected source. Shared with the read and notification blocks, so one that runs during or
// after teardown finds no backend rather than a deleted one.
struct Sink
{
    QMutex mutex;
    CoreMidiBackend *backend = nullptr;
    QHash<MIDIEndpointRef, QString> keys;
    bool virtualOn = false;
};

class CoreMidiBackend : public MidiBackend
{
public:
    CoreMidiBackend() : m_sink(std::make_shared<Sink>()) { m_sink->backend = this; }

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

    void start() override
    {
        if (!m_thread.joinable())
            m_thread = std::thread([this] { run(); });
    }

    void listenTo(const QStringList &keys) override
    {
        QMutexLocker lock(&m_mutex);
        m_wanted = keys;
        // Before the MIDI thread is up, run() applies it once it is.
        if (m_loop)
            perform(^{ applyListening(); });
    }

    // Lists the inputs again on the MIDI thread.
    void scheduleListing()
    {
        QMutexLocker lock(&m_mutex);
        if (m_loop && !m_stopping)
            perform(^{ listInputs(); });
    }

private:
    // Runs `block` on the MIDI thread. Takes m_mutex held, with m_loop set.
    void perform(void (^block)())
    {
        CFRunLoopPerformBlock(m_loop, kCFRunLoopDefaultMode, block);
        CFRunLoopWakeUp(m_loop);
    }

    // The MIDI thread. CoreMIDI calls the client's notification block on a run loop, and
    // creating the client can stall while the MIDI server starts, so neither happens on the
    // GUI thread.
    void run()
    {
        CFRunLoopRef loop = CFRunLoopGetCurrent();
        // A run loop with nothing to wait for returns at once; this keeps it waiting.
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
            applyListening();
            while (!stopping())
                CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.0, false);
        }
        // Not the client: Apple's docs say disposing a process's last client can let the MIDI
        // server exit, and then every later MIDIClientCreate in this process fails.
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

    // On the MIDI thread. False, having said why, when MIDI can't be used.
    bool setUp()
    {
        std::shared_ptr<Sink> sink = m_sink;
        OSStatus err = MIDIClientCreateWithBlock(CFSTR("Visualis"), &m_client, ^(const MIDINotification *notification) {
            // Called on the run loop current when this process first created a MIDI client,
            // which may not be this one. The client outlives the backend (see run()), so this
            // goes through the sink.
            // Apple says not to rely on setup-changed alone; listing again is cheap and the same
            // each time, so any of these does it.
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
        err = MIDIDestinationCreateWithProtocol(m_client, kVirtualName, kMIDIProtocol_1_0, &m_destination,
                                                ^(const MIDIEventList *list, void *) {
            deliver(*sink, list, 0);
        });
        // The sources still work without it, so it's left out of the list rather than failing.
        if (err != noErr) {
            m_destination = 0;
            qCWarning(lcMidi) << "MIDIDestinationCreate failed:" << err;
        }
        return true;
    }

    // On the MIDI thread: lists the inputs present now, and forgets connections to sources
    // that went away, so they're connected again when they're back.
    void listInputs()
    {
        QList<MidiInputInfo> inputs;
        if (m_destination)
            inputs.append({kVirtualKey, QString::fromCFString(kVirtualName), true});
        m_present.clear();
        for (ItemCount i = 0, count = MIDIGetNumberOfSources(); i < count; ++i) {
            const MIDIEndpointRef source = MIDIGetSource(i);
            if (!source || isOffline(source))
                continue;
            const QString name = sourceName(source);
            const QString key = QStringLiteral("source:") + name;
            m_present.insert(key, source);
            inputs.append({key, name, isIacBus(source)});
        }
        const QList<MIDIEndpointRef> present = m_present.values();
        for (const MIDIEndpointRef source : m_connected)
            if (!present.contains(source))
                disconnect(source);
        emit inputsChanged(inputs);
    }

    // On the MIDI thread: connects exactly the sources wanted now.
    void applyListening()
    {
        QStringList wanted;
        {
            QMutexLocker lock(&m_mutex);
            wanted = m_wanted;
        }
        QSet<MIDIEndpointRef> want;
        for (const QString &key : std::as_const(wanted))
            for (const MIDIEndpointRef source : m_present.values(key))
                want.insert(source);
        for (const MIDIEndpointRef source : QSet<MIDIEndpointRef>(m_connected))
            if (!want.contains(source))
                disconnect(source);
        for (const MIDIEndpointRef source : std::as_const(want)) {
            if (m_connected.contains(source))
                continue;
            const OSStatus err = MIDIPortConnectSource(m_port, source, reinterpret_cast<void *>(uintptr_t(source)));
            if (err != noErr) {
                qCWarning(lcMidi).noquote() << "Couldn't listen to MIDI input" << sourceName(source) << "error" << err;
                continue;
            }
            m_connected.insert(source);
            QMutexLocker lock(&m_sink->mutex);
            m_sink->keys.insert(source, m_present.key(source));
        }
        QMutexLocker lock(&m_sink->mutex);
        m_sink->virtualOn = wanted.contains(kVirtualKey);
    }

    void disconnect(MIDIEndpointRef source)
    {
        MIDIPortDisconnectSource(m_port, source);   // fails harmlessly for a source that's gone
        m_connected.remove(source);
        QMutexLocker lock(&m_sink->mutex);
        m_sink->keys.remove(source);
    }

    // On a CoreMIDI read thread: stamps the messages on arrival and passes them on. `source`
    // is 0 for the virtual destination.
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
        const QString key = source ? sink.keys.value(source) : sink.virtualOn ? kVirtualKey : QString();
        if (!sink.backend || key.isEmpty())
            return;
        for (visualis::MidiMessage &message : messages) {
            message.input = key;
            message.receivedNs = now;
            emit sink.backend->messageReceived(message);
        }
    }

    const std::shared_ptr<Sink> m_sink;
    std::thread m_thread;

    // Shared with the GUI thread.
    QMutex m_mutex;
    CFRunLoopRef m_loop = nullptr;
    QStringList m_wanted;
    bool m_stopping = false;

    // The MIDI thread's own.
    MIDIClientRef m_client = 0;
    MIDIPortRef m_port = 0;
    MIDIEndpointRef m_destination = 0;
    QMultiHash<QString, MIDIEndpointRef> m_present;
    QSet<MIDIEndpointRef> m_connected;
};

} // namespace

std::unique_ptr<MidiBackend> createPlatformMidiBackend()
{
    return std::make_unique<CoreMidiBackend>();
}

#include "midibackend.h"

#include <QHash>
#include <QMutex>
#include <QSet>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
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

// State that CoreMIDI's read blocks and the MIDI thread can reach: the backend, set to null when
// it's destroyed, and the key of each connected source. A block or thread that runs during or
// after teardown sees a null backend rather than a deleted one.
struct Sink
{
    QMutex mutex;
    MidiBackend *backend = nullptr;
    QHash<MIDIEndpointRef, QString> keys;
};

// Everything the MIDI thread works on. The thread shares ownership of it, so the backend can let
// go of a thread stuck in a CoreMIDI call (see ~CoreMidiBackend) without the thread then
// touching freed memory.
class MidiThread : public std::enable_shared_from_this<MidiThread>
{
public:
    MidiThread(std::shared_ptr<Sink> sink, const QString &virtualName)
        : m_sink(std::move(sink))
        , m_virtualName(virtualName)
    {
    }
    ~MidiThread()
    {
        if (m_loop)
            CFRelease(m_loop);
    }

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
        {
            std::lock_guard lock(m_doneMutex);
            m_done = true;
        }
        m_doneChanged.notify_all();
    }

    // Any thread: asks the MIDI thread to finish, and returns at once.
    void stop()
    {
        QMutexLocker lock(&m_mutex);
        m_stopping = true;
        if (m_loop) {
            CFRunLoopStop(m_loop);
            CFRunLoopWakeUp(m_loop);
        }
    }

    // Any thread: true once run() has returned, false if it hasn't within `timeout`.
    bool waitUntilDone(std::chrono::milliseconds timeout)
    {
        std::unique_lock lock(m_doneMutex);
        return m_doneChanged.wait_for(lock, timeout, [this] { return m_done; });
    }

    // Any thread: lists and connects the inputs again on the MIDI thread, with a fresh retry.
    void scheduleListing()
    {
        perform(^{
            m_retries = 1;
            listInputs();
        });
    }

private:
    // Runs `block` on the MIDI thread, unless it's finishing.
    void perform(void (^block)())
    {
        QMutexLocker lock(&m_mutex);
        if (m_loop && !m_stopping) {
            CFRunLoopPerformBlock(m_loop, kCFRunLoopDefaultMode, block);
            CFRunLoopWakeUp(m_loop);
        }
    }

    bool stopping()
    {
        QMutexLocker lock(&m_mutex);
        return m_stopping;
    }

    // Calls `emitter` with the backend, if it still exists.
    template<typename Emitter>
    void toBackend(Emitter emitter)
    {
        QMutexLocker lock(&m_sink->mutex);
        if (m_sink->backend)
            emitter(m_sink->backend);
    }

    void reportUnavailable(const char *call, OSStatus err)
    {
        qCWarning(lcMidi) << call << "failed:" << err;
        const QString reason = QStringLiteral("MIDI couldn't start (CoreMIDI error %1). Restart Visualis to try again.").arg(err);
        toBackend([&](MidiBackend *backend) { emit backend->unavailable(reason); });
    }

    // Runs on the MIDI thread. Returns false when MIDI can't be used, after reporting why.
    bool setUp()
    {
        std::shared_ptr<Sink> sink = m_sink;
        std::weak_ptr<MidiThread> self = weak_from_this();
        OSStatus err = MIDIClientCreateWithBlock(CFSTR("Visualis"), &m_client, ^(const MIDINotification *notification) {
            // CoreMIDI calls this on the run loop that was current when this process first
            // called CoreMIDI, which is the MIDI thread's run loop (see CoreMidiBackend::start).
            // The client outlives the thread (see run()), so this holds it weakly.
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
            if (const std::shared_ptr<MidiThread> thread = self.lock())
                thread->scheduleListing();
        });
        if (err != noErr) {
            m_client = 0;
            reportUnavailable("MIDIClientCreate", err);
            return false;
        }
        err = MIDIInputPortCreateWithProtocol(m_client, CFSTR("Visualis input"), kMIDIProtocol_1_0, &m_port,
                                              ^(const MIDIEventList *list, void *source) {
            deliver(*sink, list, MIDIEndpointRef(reinterpret_cast<uintptr_t>(source)));
        });
        if (err != noErr) {
            reportUnavailable("MIDIInputPortCreate", err);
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
    // the same endpoint or a new one, this connects it again. A source that couldn't be connected
    // is left out of the list, so Settings shows it as not connected, and is tried once more a
    // second later.
    void listInputs()
    {
        QHash<MIDIEndpointRef, QString> present;
        QList<MidiInputInfo> sources;
        for (ItemCount i = 0, count = MIDIGetNumberOfSources(); i < count; ++i) {
            const MIDIEndpointRef source = MIDIGetSource(i);
            if (!source || isOffline(source))
                continue;
            const QString name = sourceName(source);
            const QString key = QStringLiteral("source:") + name;
            present.insert(source, key);
            sources.append({key, name, isIacBus(source)});
        }

        const QList<MIDIEndpointRef> connected = m_connected.keys();
        for (const MIDIEndpointRef source : connected) {
            if (!present.contains(source)) {
                MIDIPortDisconnectSource(m_port, source);   // fails harmlessly for a source that's gone
                m_connected.remove(source);
            }
        }
        QSet<QString> failed;
        for (auto it = present.cbegin(); it != present.cend(); ++it) {
            if (m_connected.contains(it.key())) {
                m_connected[it.key()] = it.value();   // renamed
                continue;
            }
            const OSStatus err = MIDIPortConnectSource(m_port, it.key(), reinterpret_cast<void *>(uintptr_t(it.key())));
            if (err == noErr) {
                m_connected.insert(it.key(), it.value());
            } else {
                qCWarning(lcMidi).noquote() << "Couldn't listen to MIDI input" << it.value() << "error" << err;
                failed.insert(it.value());
            }
        }
        {
            QMutexLocker lock(&m_sink->mutex);
            m_sink->keys = m_connected;
        }

        // Listed when any endpoint with its key is connected: of two identical interfaces, one
        // that failed doesn't hide the one that's working. `failed` only decides the retry.
        QSet<QString> connectedKeys;
        for (const QString &key : std::as_const(m_connected))
            connectedKeys.insert(key);
        QList<MidiInputInfo> inputs;
        if (m_destination)
            inputs.append({kVirtualKey, m_virtualName, true});
        for (const MidiInputInfo &source : std::as_const(sources))
            if (connectedKeys.contains(source.key))
                inputs.append(source);
        toBackend([&](MidiBackend *backend) { emit backend->inputsChanged(inputs); });

        if (!failed.isEmpty() && m_retries > 0) {
            --m_retries;
            std::weak_ptr<MidiThread> self = weak_from_this();
            CFRunLoopTimerRef retry = CFRunLoopTimerCreateWithHandler(nullptr, CFAbsoluteTimeGetCurrent() + 1.0, 0, 0, 0,
                                                                      ^(CFRunLoopTimerRef) {
                if (const std::shared_ptr<MidiThread> thread = self.lock())
                    thread->listInputs();
            });
            CFRunLoopAddTimer(m_loop, retry, kCFRunLoopDefaultMode);
            CFRelease(retry);   // the run loop holds it until it fires
        }
    }

    // Runs on a CoreMIDI read thread. Stamps the messages with their arrival time and passes
    // them on. `source` is 0 for the virtual destination.
    static void deliver(Sink &sink, const MIDIEventList *list, MIDIEndpointRef source)
    {
        const qint64 now = steadyNowNs();
        QList<visualis::MidiMessage> messages;
        const MIDIEventPacket *packet = &list->packet[0];
        for (UInt32 i = 0; i < list->numPackets; ++i) {
            messages += visualis::parseUmpWords(packet->words, packet->wordCount);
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

    // Shared with other threads.
    QMutex m_mutex;
    CFRunLoopRef m_loop = nullptr;
    bool m_stopping = false;
    std::mutex m_doneMutex;
    std::condition_variable m_doneChanged;
    bool m_done = false;

    // Used only by the MIDI thread.
    MIDIClientRef m_client = 0;
    MIDIPortRef m_port = 0;
    MIDIEndpointRef m_destination = 0;
    // Each connected source's key.
    QHash<MIDIEndpointRef, QString> m_connected;
    // Connect retries left for this setup change.
    int m_retries = 1;
};

class CoreMidiBackend : public MidiBackend
{
public:
    explicit CoreMidiBackend(const QString &virtualName)
        : m_sink(std::make_shared<Sink>())
        , m_midiThread(std::make_shared<MidiThread>(m_sink, virtualName))
    {
        m_sink->backend = this;
    }

    ~CoreMidiBackend() override
    {
        {
            QMutexLocker lock(&m_sink->mutex);
            m_sink->backend = nullptr;
        }
        m_midiThread->stop();
        if (!m_thread.joinable())
            return;
        // A CoreMIDI call that never returns, such as creating the client while the MIDI server
        // is wedged, mustn't hang quitting. The thread owns what it works on, so it can be left.
        if (m_midiThread->waitUntilDone(std::chrono::seconds(2))) {
            m_thread.join();
        } else {
            qCWarning(lcMidi) << "The MIDI thread didn't finish; leaving it.";
            m_thread.detach();
        }
    }

    // CoreMIDI delivers a process's notifications on the run loop of its first MIDI call. So
    // nothing in Visualis calls CoreMIDI before this, and the MIDI thread makes the first call.
    void start() override
    {
        if (!m_thread.joinable())
            m_thread = std::thread([thread = m_midiThread] { thread->run(); });
    }

private:
    const std::shared_ptr<Sink> m_sink;
    const std::shared_ptr<MidiThread> m_midiThread;
    std::thread m_thread;
};

} // namespace

std::unique_ptr<MidiBackend> createPlatformMidiBackend(const QString &virtualName)
{
    return std::make_unique<CoreMidiBackend>(virtualName);
}

#pragma once

#include "midi/midibackend.h"

// A MidiBackend for tests. Like the CoreMIDI backend, it receives from every input that's
// present. An input that's unplugged sends nothing until it's plugged in again.
class FakeMidiBackend : public MidiBackend
{
public:
    explicit FakeMidiBackend(QList<MidiInputInfo> present = {}) : m_present(std::move(present)) {}

    void start() override
    {
        m_started = true;
        if (!m_unavailableReason.isEmpty())
            emit unavailable(m_unavailableReason);
        else
            emit inputsChanged(m_present);
    }

    // Starting reports this instead of listing inputs. `supported` false is a platform with no
    // MIDI backend, true is CoreMIDI failing to start.
    void setUnavailable(const QString &reason, bool supported = true)
    {
        m_unavailableReason = reason;
        m_supported = supported;
    }
    bool isSupported() const override { return m_supported; }
    // A device plugged in, or a sender such as Playback starting.
    void plugIn(const MidiInputInfo &input)
    {
        m_present.append(input);
        if (m_started)
            emit inputsChanged(m_present);
    }
    // A device unplugged, or a sender quitting. Every input with this key is removed.
    void unplug(const QString &key)
    {
        m_present.removeIf([&](const MidiInputInfo &input) { return input.key == key; });
        if (m_started)
            emit inputsChanged(m_present);
    }
    // Sends `message` from the input `key`, stamped as arriving at `receivedNs`. An input that
    // isn't present sends nothing.
    void send(const QString &key, visualis::MidiMessage message, qint64 receivedNs = 1)
    {
        if (!std::any_of(m_present.cbegin(), m_present.cend(), [&](const MidiInputInfo &input) { return input.key == key; }))
            return;
        sendAnyway(key, message, receivedNs);
    }
    // Delivers `message` even from an input that isn't present, as if CoreMIDI had queued it
    // before the input went away.
    void sendAnyway(const QString &key, visualis::MidiMessage message, qint64 receivedNs = 1)
    {
        message.input = key;
        message.receivedNs = receivedNs;
        emit messageReceived(message);
    }

private:
    QList<MidiInputInfo> m_present;
    QString m_unavailableReason;
    bool m_supported = true;
    bool m_started = false;
};

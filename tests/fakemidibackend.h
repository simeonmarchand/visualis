#pragma once

#include "midi/midibackend.h"

#include <QSet>

// A MidiBackend for tests that behaves as CoreMIDI does: a connection is to an endpoint, so an
// input that goes away loses its connection, and when it comes back it's listed but not
// connected until listenTo names it again.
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
    void listenTo(const QStringList &keys) override
    {
        m_connected.clear();
        for (const MidiInputInfo &input : std::as_const(m_present))
            if (keys.contains(input.key))
                m_connected.insert(input.key);
    }

    // Starting reports this instead of listing inputs.
    void setUnavailable(const QString &reason) { m_unavailableReason = reason; }
    // A device plugged in, or a sender (Playback) starting: a new endpoint, not connected yet.
    void plugIn(const MidiInputInfo &input)
    {
        m_present.append(input);
        if (m_started)
            emit inputsChanged(m_present);
    }
    // A device unplugged, or a sender quitting: every endpoint with this key goes.
    void unplug(const QString &key)
    {
        m_present.removeIf([&](const MidiInputInfo &input) { return input.key == key; });
        m_connected.remove(key);
        if (m_started)
            emit inputsChanged(m_present);
    }
    // Sends `message` from the input `key`, as arriving at `receivedNs`. False when the input
    // isn't connected, so nothing arrives.
    bool send(const QString &key, visualis::MidiMessage message, qint64 receivedNs = 1)
    {
        if (!m_connected.contains(key))
            return false;
        message.input = key;
        message.receivedNs = receivedNs;
        emit messageReceived(message);
        return true;
    }
    // Delivers `message` as if CoreMIDI had queued it before a disconnect took effect.
    void sendAnyway(const QString &key, visualis::MidiMessage message)
    {
        message.input = key;
        emit messageReceived(message);
    }

    QSet<QString> connected() const { return m_connected; }

private:
    QList<MidiInputInfo> m_present;
    QSet<QString> m_connected;
    QString m_unavailableReason;
    bool m_started = false;
};

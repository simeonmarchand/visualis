#pragma once

#include "midibackend.h"

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class QJSEngine;
class QQmlEngine;

// The MIDI inputs Visualis listens to (#380), chosen in the MIDI pane of Settings and saved per
// computer (plan 7), like display assignments. Before the operator makes a pick, Visualis
// listens to its virtual destination and the IAC bus. An input that disconnects stays listed,
// and Visualis listens to it again when it's back, without restarting the app.
class MidiInputs : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // [{key, name, chosen, present}]: the inputs present now, then chosen ones that aren't.
    Q_PROPERTY(QVariantList inputs READ inputsForQml NOTIFY inputsChanged)
    // Why MIDI can't be used on this computer; "" when it can.
    Q_PROPERTY(QString unavailableReason READ unavailableReason NOTIFY inputsChanged)
    // Whether this platform has MIDI at all; false on Linux and Windows for now. MIDI that's
    // supported can still be unavailable, as when CoreMIDI fails to start.
    Q_PROPERTY(bool supported READ supported CONSTANT)
    // Whether a chosen input is connected, so cues can arrive. The MIDI light (#383) shows it.
    Q_PROPERTY(bool listening READ listening NOTIFY inputsChanged)
    // On for a moment after each message from a chosen input, so the MIDI light flashes.
    Q_PROPERTY(bool receiving READ receiving NOTIFY receivingChanged)
    // Whether MIDI cues run (#384). The operator turns MIDI off from the toolbar's MIDI light, and
    // it stays off on this computer until turned on. Messages still come through while it's off,
    // so the cue log and learn mode see them; InputMappings runs no command for them.
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)

public:
    struct Input
    {
        QString key;
        QString name;
        bool chosen = false;
        bool present = false;
        friend bool operator==(const Input &, const Input &) = default;
    };

    explicit MidiInputs(std::unique_ptr<MidiBackend> backend, QObject *parent = nullptr);
    ~MidiInputs() override;
    // QML's instance gets the platform backend without starting it. main() starts it, so a test
    // that loads the UI never uses the computer's MIDI system.
    static MidiInputs *create(QQmlEngine *, QJSEngine *);
    // Sets the backend the next QML instance gets, for tests. Null restores the platform backend.
    static void setQmlBackendFactory(std::function<std::unique_ptr<MidiBackend>()> factory);

    void start();

    QList<Input> inputs() const { return m_inputs; }
    QString unavailableReason() const { return m_unavailableReason; }
    bool supported() const { return m_backend->isSupported(); }
    bool listening() const { return !m_listening.isEmpty(); }
    bool receiving() const { return m_receiving; }
    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    // The input's name. A chosen input keeps its name while disconnected. An unlisted input shows its key.
    QString nameOf(const QString &key) const;
    Q_INVOKABLE void setChosen(const QString &key, bool chosen);

signals:
    void inputsChanged();
    void receivingChanged();
    void enabledChanged();
    // A message from a chosen input, with the time it arrived. MIDI cues run from these.
    void messageReceived(const visualis::MidiMessage &message);

private:
    // An input the operator chose, with its name to show when it isn't present.
    struct Picked
    {
        QString key;
        QString name;
    };

    QVariantList inputsForQml() const;
    void setPresent(const QList<MidiInputInfo> &present);
    // The keys chosen now. These are the saved pick, or the inputs on by default if there's no
    // pick yet.
    QStringList chosenKeys() const;
    // Rebuilds `inputs` and the keys listened to.
    void refresh();
    void save() const;
    void setReceiving(bool receiving);

    std::unique_ptr<MidiBackend> m_backend;
    // The operator's pick, unset until the operator first chooses.
    std::optional<QList<Picked>> m_picked;
    QList<MidiInputInfo> m_present;
    QList<Input> m_inputs;
    // The keys that are both chosen and present. Only their messages are passed on.
    QStringList m_listening;
    QString m_unavailableReason;
    bool m_receiving = false;
    bool m_enabled = true;
    QTimer m_receivingTimer;
};

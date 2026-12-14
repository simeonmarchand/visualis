#pragma once

#include "midibackend.h"

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class QJSEngine;
class QQmlEngine;

// The MIDI inputs Visualis listens to (#380), picked in Settings → MIDI and saved per computer
// (plan 7), like display assignments. Before any pick, it listens to the Visualis virtual
// destination and the IAC bus. An input that disconnects stays listed, and is listened to again
// when it's back, without restarting the app.
class MidiInputs : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // [{key, name, chosen, present}]: the inputs present now, then chosen ones that aren't.
    Q_PROPERTY(QVariantList inputs READ inputsForQml NOTIFY inputsChanged)
    // Why MIDI can't be used on this computer; "" when it can.
    Q_PROPERTY(QString unavailableReason READ unavailableReason NOTIFY inputsChanged)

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
    // QML's instance has the platform backend, not started: main() starts it, so a test that
    // loads the UI never touches the computer's MIDI.
    static MidiInputs *create(QQmlEngine *, QJSEngine *);
    // For tests: the backend the next QML instance gets. Null goes back to the platform's.
    static void setQmlBackendFactory(std::function<std::unique_ptr<MidiBackend>()> factory);

    void start();

    QList<Input> inputs() const { return m_inputs; }
    QString unavailableReason() const { return m_unavailableReason; }
    Q_INVOKABLE void setChosen(const QString &key, bool chosen);

signals:
    void inputsChanged();
    // A message from a chosen input, with the time it arrived: what MIDI cues run from.
    void messageReceived(const visualis::MidiMessage &message);

private:
    // An input the operator picked, with its name for when it isn't present.
    struct Picked
    {
        QString key;
        QString name;
    };

    QVariantList inputsForQml() const;
    void setPresent(const QList<MidiInputInfo> &present);
    // The keys chosen now: the saved pick, or before one, the inputs on by default.
    QStringList chosenKeys() const;
    // Rebuilds `inputs` and the keys listened to.
    void refresh();
    void save() const;

    std::unique_ptr<MidiBackend> m_backend;
    // The operator's pick; none until the first.
    std::optional<QList<Picked>> m_picked;
    QList<MidiInputInfo> m_present;
    QList<Input> m_inputs;
    // The keys whose messages are passed on: chosen and present.
    QStringList m_listening;
    QString m_unavailableReason;
};

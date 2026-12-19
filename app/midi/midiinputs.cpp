#include "midiinputs.h"

#include <QQmlEngine>
#include <QSet>
#include <QSettings>

#include <algorithm>
#include <chrono>

namespace {

// Saved per computer, beside the output settings (plan 7).
const QString kSettingsKey = QStringLiteral("midi/inputs");
const QString kOffKey = QStringLiteral("midi/off");

std::function<std::unique_ptr<MidiBackend>()> &qmlBackendFactory()
{
    static std::function<std::unique_ptr<MidiBackend>()> factory;
    return factory;
}

} // namespace

MidiInputs::MidiInputs(std::unique_ptr<MidiBackend> backend, QObject *parent)
    : QObject(parent)
    , m_backend(std::move(backend))
{
    connect(m_backend.get(), &MidiBackend::inputsChanged, this, &MidiInputs::setPresent);
    connect(m_backend.get(), &MidiBackend::unavailable, this, [this](const QString &reason) {
        m_unavailableReason = reason;
        emit inputsChanged();
    });
    // Queued when the backend emits on its own thread, so this runs on this object's thread.
    connect(m_backend.get(), &MidiBackend::messageReceived, this, [this](const visualis::MidiMessage &message) {
        if (!m_listening.contains(message.input))
            return;
        emit messageReceived(message);
        // Runs after the cue, so the light never delays it.
        setReceiving(true);
        m_receivingTimer.start();
    });
    m_receivingTimer.setSingleShot(true);
    m_receivingTimer.setInterval(std::chrono::milliseconds(150));
    connect(&m_receivingTimer, &QTimer::timeout, this, [this] { setReceiving(false); });

    QSettings settings;
    m_enabled = !settings.value(kOffKey, false).toBool();
    if (settings.contains(kSettingsKey + QStringLiteral("/size"))) {
        QList<Picked> picked;
        const int count = settings.beginReadArray(kSettingsKey);
        for (int i = 0; i < count; ++i) {
            settings.setArrayIndex(i);
            const QString key = settings.value("key").toString();
            if (!key.isEmpty())
                picked.append({key, settings.value("name").toString()});
        }
        settings.endArray();
        m_picked = picked;
    }
}

MidiInputs::~MidiInputs() = default;

MidiInputs *MidiInputs::create(QQmlEngine *, QJSEngine *)
{
    const auto &factory = qmlBackendFactory();
    return new MidiInputs(factory ? factory() : createPlatformMidiBackend());
}

void MidiInputs::setQmlBackendFactory(std::function<std::unique_ptr<MidiBackend>()> factory)
{
    qmlBackendFactory() = std::move(factory);
}

void MidiInputs::start()
{
    m_backend->start();
}

void MidiInputs::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    QSettings settings;
    if (enabled)
        settings.remove(kOffKey);
    else
        settings.setValue(kOffKey, true);
    // Logged so a missed cue can be traced to MIDI being off at the time.
    qCInfo(lcMidi) << (enabled ? "MIDI turned on" : "MIDI turned off");
    emit enabledChanged();
}

void MidiInputs::setPresent(const QList<MidiInputInfo> &present)
{
    m_present = present;
    refresh();
}

QStringList MidiInputs::chosenKeys() const
{
    QStringList keys;
    if (m_picked) {
        for (const Picked &input : *m_picked)
            keys.append(input.key);
        return keys;
    }
    for (const MidiInputInfo &input : m_present)
        if (input.defaultOn)
            keys.append(input.key);
    return keys;
}

void MidiInputs::refresh()
{
    const QStringList chosen = chosenKeys();
    QList<Input> inputs;
    QSet<QString> listed;
    QStringList listening;
    for (const MidiInputInfo &input : std::as_const(m_present)) {
        // Two identical interfaces share a key, so they're listed, chosen and listened to as one.
        if (listed.contains(input.key))
            continue;
        listed.insert(input.key);
        const bool isChosen = chosen.contains(input.key);
        inputs.append({input.key, input.name, isChosen, true});
        if (isChosen)
            listening.append(input.key);
    }
    if (m_picked) {
        for (const Picked &input : std::as_const(*m_picked))
            if (!listed.contains(input.key))
                inputs.append({input.key, input.name, true, false});
    }
    // Logged so a missed cue can be traced to an input that dropped out during the service.
    for (const Input &input : std::as_const(inputs)) {
        const auto was = std::find_if(m_inputs.cbegin(), m_inputs.cend(), [&](const Input &i) { return i.key == input.key; });
        if (input.chosen && was != m_inputs.cend() && was->chosen && was->present != input.present)
            qCInfo(lcMidi).noquote() << "MIDI input" << input.name << (input.present ? "is back" : "disconnected");
    }
    m_listening = listening;
    if (inputs != m_inputs) {
        m_inputs = inputs;
        emit inputsChanged();
    }
}

void MidiInputs::setChosen(const QString &key, bool chosen)
{
    QList<Picked> picked;
    for (const Input &input : std::as_const(m_inputs))
        if (input.chosen && input.key != key)
            picked.append({input.key, input.name});
    if (chosen) {
        const auto it = std::find_if(m_inputs.cbegin(), m_inputs.cend(), [&](const Input &input) { return input.key == key; });
        if (it == m_inputs.cend())
            return;
        picked.append({key, it->name});
    }
    m_picked = picked;
    save();
    refresh();
}

void MidiInputs::save() const
{
    QSettings settings;
    settings.remove(kSettingsKey);
    settings.beginWriteArray(kSettingsKey, int(m_picked->size()));
    for (int i = 0; i < m_picked->size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("key", m_picked->at(i).key);
        settings.setValue("name", m_picked->at(i).name);
    }
    settings.endArray();
}

QString MidiInputs::nameOf(const QString &key) const
{
    const auto it = std::find_if(m_inputs.cbegin(), m_inputs.cend(), [&](const Input &input) { return input.key == key; });
    return it != m_inputs.cend() ? it->name : key;
}

void MidiInputs::setReceiving(bool receiving)
{
    if (m_receiving == receiving)
        return;
    m_receiving = receiving;
    emit receivingChanged();
}

QVariantList MidiInputs::inputsForQml() const
{
    QVariantList inputs;
    for (const Input &input : m_inputs)
        inputs.append(QVariantMap{{"key", input.key}, {"name", input.name}, {"chosen", input.chosen}, {"present", input.present}});
    return inputs;
}

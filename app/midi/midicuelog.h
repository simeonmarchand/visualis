#pragma once

#include "midi/midimessage.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class MidiInputs;
class QJSEngine;
class QQmlEngine;

// The cue log (#383): the MIDI messages that came from the inputs in use since Visualis started,
// newest first, each with what it did, so a missed cue can be traced after a service. The MIDI
// pane in Settings shows it, and the MIDI light in the toolbar flashes with it. It's kept in
// memory only: the app log keeps the commands cues ran across restarts.
class MidiCueLog : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // On for a moment after each message, for the MIDI light.
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)

public:
    enum class Outcome {
        Ran,           // ran its command
        NothingToDo,   // ran its command, which had nothing to do
        NoMapping,     // no row maps it, or no row can map its kind
        Learn,         // learn mode took it (#382), so it ran nothing
    };

    enum Role {
        TimeRole = Qt::UserRole + 1,   // "HH:mm:ss", when it was handled
        InputRole,                     // the input's name
        MessageRole,                   // describe(message)
        ResultRole,                    // what it did, as the operator reads it
        OutcomeRole,                   // "ran", "nothing_to_do", "no_mapping" or "learn"
    };

    // A service sends a few hundred cues, each usually followed by a Note Off.
    static constexpr int kCapacity = 1000;

    explicit MidiCueLog(MidiInputs *inputs, QObject *parent = nullptr);
    static MidiCueLog *create(QQmlEngine *qml, QJSEngine *);

    bool active() const { return m_active; }

    // Adds the message at the top with what it did, and drops the oldest entry past kCapacity.
    void add(const visualis::MidiMessage &message, Outcome outcome, const QString &result);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void activeChanged();

private:
    struct Entry
    {
        QString time;
        QString input;
        QString message;
        QString result;
        Outcome outcome;
    };

    void setActive(bool active);

    QPointer<MidiInputs> m_inputs;
    QList<Entry> m_entries;   // newest first
    bool m_active = false;
    QTimer m_lightTimer;
};

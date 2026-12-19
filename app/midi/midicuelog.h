#pragma once

#include "midi/midimessage.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

class MidiInputs;
class QJSEngine;
class QQmlEngine;

// The cue log (#383) lists the MIDI messages from the chosen inputs since Visualis started,
// newest first, each with what it did, so the operator can trace a missed cue after a service.
// The MIDI pane in Settings shows it. The cue log lives in memory only. The app log keeps the
// commands cues ran across restarts.
class MidiCueLog : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    enum class Outcome {
        Ran,           // ran its command
        NothingToDo,   // ran its command, which had nothing to do
        NoMapping,     // no row maps it, or no row can map its kind
        Learn,         // learn mode took it (#382), so it ran nothing
    };
    Q_ENUM(Outcome)

    enum Role {
        TimeRole = Qt::UserRole + 1,   // "HH:mm:ss", when it was handled
        InputRole,                     // the input's name
        MessageRole,                   // midiText(message)
        ResultRole,                    // what it did, as the operator reads it
        OutcomeRole,                   // Outcome
    };

    // A service sends a few hundred cues, each usually followed by a Note Off.
    static constexpr int kCapacity = 1000;

    explicit MidiCueLog(MidiInputs *inputs, QObject *parent = nullptr);
    static MidiCueLog *create(QQmlEngine *qml, QJSEngine *);

    // Adds the message at the top, and drops the oldest entry past kCapacity. `result` is what
    // it did, such as the command it ran. The log adds "(nothing to do)" for NothingToDo.
    // An unmapped Control Change, Pitch Bend or pressure message that follows one of the same
    // kind, channel and input adds to that entry's count instead, so a stream of them, such as
    // Ableton's automation, can't push the cues out of the log.
    void add(const visualis::MidiMessage &message, Outcome outcome, const QString &result);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    struct Entry
    {
        QString time;
        QString input;
        QString message;
        QString result;
        Outcome outcome;
        // What a stream's next message must share to be counted in this entry.
        QString inputKey;
        visualis::MidiMessage::Kind kind;
        int channel = 0;
        int count = 1;
    };

    // Whether `message` continues the stream in the newest entry.
    bool continuesStream(const visualis::MidiMessage &message, Outcome outcome) const;

    QPointer<MidiInputs> m_inputs;
    QList<Entry> m_entries;   // newest first
};

#pragma once

#include "midi/midimessage.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

#include <functional>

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
        Learn,         // learn mode learned or refused it (#382), so it ran nothing
        LearnSkipped,  // learn mode skipped it, such as Bank Select or a Note Off
        MidiOff,       // a row maps it, but MIDI was off (#384), so it ran nothing
    };
    Q_ENUM(Outcome)

    enum Role {
        TimeRole = Qt::UserRole + 1,   // "HH:mm:ss", when it was handled
        InputRole,                     // the input's name
        MessageRole,                   // midiText(message)
        ResultRole,                    // what it did, as the operator reads it
        OutcomeRole,                   // Outcome
        SerialRole,                    // names the entry, whose row changes as cues come in
    };

    // A service sends a few hundred cues, each usually followed by a Note Off.
    static constexpr int kCapacity = 1000;
    // Automation sends every few tens of milliseconds; cues come seconds apart.
    static constexpr int kStreamGapMs = 1000;

    explicit MidiCueLog(MidiInputs *inputs, QObject *parent = nullptr);
    static MidiCueLog *create(QQmlEngine *qml, QJSEngine *);

    // Adds the message at the top, and drops the oldest entry past kCapacity. `result` is what
    // it did, such as the command it ran. The log adds "(nothing to do)" for NothingToDo.
    // An unmapped (or learn-skipped) Control Change, Pitch Bend or pressure message that comes
    // within kStreamGapMs of one of the same kind, channel and input adds to that entry's count
    // instead, so a stream of them, such as Ableton's automation, can't push the cues out of
    // the log. Cues sent seconds apart keep their own entries and times.
    void add(const visualis::MidiMessage &message, Outcome outcome, const QString &result);

    // Where the log reads the time, for tests. The default is the system clock.
    void setClock(std::function<QDateTime()> clock) { m_clock = std::move(clock); }

    // Returns the entry as one line for the clipboard (#573), with tabs between its columns. Returns "" if there is no
    // such row.
    Q_INVOKABLE QString rowText(int row) const;
    // Returns every entry, newest first, one per line.
    Q_INVOKABLE QString allText() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    struct Entry
    {
        QDateTime time;   // when it was handled, or for a stream, its latest message
        QString input;
        QString message;
        QString result;
        Outcome outcome;
        // What a stream's next message must share to be counted in this entry.
        QString inputKey;
        visualis::MidiMessage::Kind kind;
        int channel = 0;
        int serial = 0;
        int count = 1;
    };

    // Whether `message` continues the stream in the newest entry.
    bool continuesStream(const visualis::MidiMessage &message, Outcome outcome, const QDateTime &now) const;

    QPointer<MidiInputs> m_inputs;
    QList<Entry> m_entries;   // newest first
    int m_lastSerial = 0;
    std::function<QDateTime()> m_clock = [] { return QDateTime::currentDateTime(); };
};

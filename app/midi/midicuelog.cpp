#include "midi/midicuelog.h"

#include "midi/midiinputs.h"

#include <QQmlEngine>
#include <QTime>

using namespace visualis;

MidiCueLog::MidiCueLog(MidiInputs *inputs, QObject *parent)
    : QAbstractListModel(parent)
    , m_inputs(inputs)
{
}

MidiCueLog *MidiCueLog::create(QQmlEngine *qml, QJSEngine *)
{
    return new MidiCueLog(qml->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs"));
}

bool MidiCueLog::continuesStream(const MidiMessage &message, Outcome outcome) const
{
    using Kind = MidiMessage::Kind;
    // Notes and program changes are cues, or the Note Offs after them, so each keeps its entry.
    const bool stream = message.kind == Kind::ControlChange || message.kind == Kind::PitchBend
                        || message.kind == Kind::ChannelPressure || message.kind == Kind::PolyPressure;
    if (!stream || outcome != Outcome::NoMapping || m_entries.isEmpty())
        return false;
    const Entry &top = m_entries.first();
    return top.outcome == Outcome::NoMapping && top.kind == message.kind && top.channel == message.channel
           && top.inputKey == message.input;
}

void MidiCueLog::add(const MidiMessage &message, Outcome outcome, const QString &result)
{
    const QString time = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    if (continuesStream(message, outcome)) {
        Entry &top = m_entries.first();
        top.time = time;
        top.message = midiText(message);
        ++top.count;
        emit dataChanged(index(0), index(0));
        return;
    }
    if (m_entries.size() >= kCapacity) {
        beginRemoveRows({}, kCapacity - 1, int(m_entries.size()) - 1);
        m_entries.resize(kCapacity - 1);
        endRemoveRows();
    }
    const QString input = m_inputs ? m_inputs->nameOf(message.input) : message.input;
    beginInsertRows({}, 0, 0);
    m_entries.prepend({time, input, midiText(message), result, outcome, message.input, message.kind, message.channel});
    endInsertRows();
}

int MidiCueLog::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant MidiCueLog::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return {};
    const Entry &e = m_entries[index.row()];
    switch (role) {
    case TimeRole: return e.time;
    case InputRole: return e.input;
    case MessageRole: return e.message;
    case ResultRole:
        if (e.outcome == Outcome::NothingToDo)
            return e.result + QStringLiteral(" (nothing to do)");
        return e.count > 1 ? QStringLiteral("%1 (%2 messages)").arg(e.result).arg(e.count) : e.result;
    case OutcomeRole: return int(e.outcome);
    }
    return {};
}

QHash<int, QByteArray> MidiCueLog::roleNames() const
{
    return {{TimeRole, "time"}, {InputRole, "input"}, {MessageRole, "message"}, {ResultRole, "result"}, {OutcomeRole, "outcome"}};
}

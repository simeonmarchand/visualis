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

void MidiCueLog::add(const MidiMessage &message, Outcome outcome, const QString &result)
{
    if (m_entries.size() >= kCapacity) {
        beginRemoveRows({}, kCapacity - 1, int(m_entries.size()) - 1);
        m_entries.resize(kCapacity - 1);
        endRemoveRows();
    }
    const QString input = m_inputs ? m_inputs->nameOf(message.input) : message.input;
    beginInsertRows({}, 0, 0);
    m_entries.prepend({QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), input, midiText(message), result, outcome});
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
    case ResultRole: return e.outcome == Outcome::NothingToDo ? e.result + QStringLiteral(" (nothing to do)") : e.result;
    case OutcomeRole: return int(e.outcome);
    }
    return {};
}

QHash<int, QByteArray> MidiCueLog::roleNames() const
{
    return {{TimeRole, "time"}, {InputRole, "input"}, {MessageRole, "message"}, {ResultRole, "result"}, {OutcomeRole, "outcome"}};
}

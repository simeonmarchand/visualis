#include "midi/midicuelog.h"

#include "midi/midiinputs.h"

#include <QQmlEngine>
#include <QTime>

#include <algorithm>
#include <chrono>

using namespace visualis;

MidiCueLog::MidiCueLog(MidiInputs *inputs, QObject *parent)
    : QAbstractListModel(parent)
    , m_inputs(inputs)
{
    m_lightTimer.setSingleShot(true);
    m_lightTimer.setInterval(std::chrono::milliseconds(150));
    connect(&m_lightTimer, &QTimer::timeout, this, [this] { setActive(false); });
}

MidiCueLog *MidiCueLog::create(QQmlEngine *qml, QJSEngine *)
{
    return new MidiCueLog(qml->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs"));
}

void MidiCueLog::add(const MidiMessage &message, Outcome outcome, const QString &result)
{
    QString input = message.input;
    if (m_inputs) {
        const QList<MidiInputs::Input> inputs = m_inputs->inputs();
        const auto it = std::find_if(inputs.cbegin(), inputs.cend(), [&](const MidiInputs::Input &i) { return i.key == message.input; });
        if (it != inputs.cend())
            input = it->name;
    }
    if (m_entries.size() >= kCapacity) {
        beginRemoveRows({}, kCapacity - 1, int(m_entries.size()) - 1);
        m_entries.resize(kCapacity - 1);
        endRemoveRows();
    }
    beginInsertRows({}, 0, 0);
    m_entries.prepend({QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), input, describe(message), result, outcome});
    endInsertRows();

    setActive(true);
    m_lightTimer.start();
}

void MidiCueLog::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    emit activeChanged();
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
    case ResultRole: return e.result;
    case OutcomeRole:
        switch (e.outcome) {
        case Outcome::Ran: return QStringLiteral("ran");
        case Outcome::NothingToDo: return QStringLiteral("nothing_to_do");
        case Outcome::NoMapping: return QStringLiteral("no_mapping");
        case Outcome::Learn: return QStringLiteral("learn");
        }
    }
    return {};
}

QHash<int, QByteArray> MidiCueLog::roleNames() const
{
    return {{TimeRole, "time"}, {InputRole, "input"}, {MessageRole, "message"}, {ResultRole, "result"}, {OutcomeRole, "outcome"}};
}

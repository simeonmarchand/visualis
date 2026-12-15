#include "input/inputmappings.h"

#include "library/songlibrary.h"
#include "live/commands.h"
#include "live/commandsqml.h"
#include "midi/midiinputs.h"

#include <QKeySequence>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QSettings>
#include <QUuid>

using namespace visualis;

Q_LOGGING_CATEGORY(lcMappings, "visualis.mappings")

namespace {

const QString kSettingKey = QStringLiteral("input_mappings");
// The profile this computer uses, beside its MIDI inputs (plan 7).
const QString kActiveKey = QStringLiteral("input/profile");

using Source = Mapping::Source;
using Pass = Mapping::Pass;

QString argumentKind(const QString &command)
{
    switch (commandArgument(command)) {
    case CommandArgument::SlideIndex: return QStringLiteral("slide");
    case CommandArgument::ItemIndex: return QStringLiteral("item");
    case CommandArgument::GroupKey: return QStringLiteral("group");
    case CommandArgument::None: break;
    }
    return {};
}

// Why the operator window can't use `key` for a mapping: it already means something there.
QString reservedKeyProblem(const QString &key)
{
    const QKeySequence seq = QKeySequence::fromString(key, QKeySequence::PortableText);
    if (seq.isEmpty())
        return {};
    if (seq.count() > 1)
        return QStringLiteral("A mapping takes one key, not \"%1\".").arg(key);
    const QKeyCombination combo = seq[0];
    const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
    const Qt::Key k = combo.key();
    // Cmd (Ctrl in Qt's names) is for the menus and the hard-coded keys, such as Cmd+1 to 4.
    if (mods & Qt::ControlModifier)
        return QStringLiteral("Keys with Cmd are kept for the menus.");
    if (mods == Qt::NoModifier && (k == Qt::Key_Return || k == Qt::Key_Enter))
        return QStringLiteral("Return takes the selected item live.");
    if (mods == Qt::AltModifier && (k == Qt::Key_Up || k == Qt::Key_Down))
        return QStringLiteral("Option+Up and Option+Down move the selected item.");
    if (mods == Qt::AltModifier && k == Qt::Key_K)
        return QStringLiteral("Option+K opens Key Mappings.");
    if (mods == Qt::ShiftModifier && k >= Qt::Key_A && k <= Qt::Key_Z)
        return QStringLiteral("Shift and a letter jump to a group (Settings > Groups).");
    return {};
}

int unusedNote(const QList<Mapping> &rows)
{
    for (int note = 60; note < 60 + 128; ++note) {
        Mapping m;
        m.source = Source::NoteOn;
        m.number = note % 128;
        if (std::none_of(rows.cbegin(), rows.cend(), [&](const Mapping &o) { return sameTrigger(o, m); }))
            return note % 128;
    }
    return 60;
}

QString describe(const MidiMessage &m)
{
    switch (m.kind) {
    case MidiMessage::Kind::NoteOn:
        return QStringLiteral("Note On %1 (velocity %2), channel %3").arg(m.data1).arg(m.data2).arg(m.channel);
    case MidiMessage::Kind::ProgramChange:
        return QStringLiteral("Program Change %1, channel %2").arg(m.data1).arg(m.channel);
    case MidiMessage::Kind::ControlChange:
        return QStringLiteral("Control Change %1 = %2, channel %3").arg(m.data1).arg(m.data2).arg(m.channel);
    default:
        return QStringLiteral("MIDI message");
    }
}

} // namespace

InputMappings::InputMappings(SongLibrary *songs, QObject *parent)
    : QAbstractListModel(parent)
    , m_songs(songs)
{
    if (songs)
        connect(songs, &SongLibrary::libraryChanged, this, &InputMappings::reload);
    reload();
}

InputMappings *InputMappings::create(QQmlEngine *qml, QJSEngine *)
{
    auto *mappings = new InputMappings(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
    QPointer<Commands> commands = qml->singletonInstance<Commands *>("Visualis.Ui", "Commands");
    mappings->setRunner([commands](const QString &command, const QVariant &argument) {
        return commands && commands->run(command, argument);
    });
    if (auto *midi = qml->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs"))
        connect(midi, &MidiInputs::messageReceived, mappings, &InputMappings::handleMidi);
    return mappings;
}

Library *InputMappings::library() const
{
    return m_songs ? m_songs->library() : nullptr;
}

void InputMappings::reload()
{
    const Library *lib = library();
    const QString json = lib ? lib->setting(kSettingKey) : QString();
    QStringList warnings;
    beginResetModel();
    m_profiles = json.isEmpty() ? MappingProfiles{defaultProfile()} : profilesFromJson(json, &warnings);
    const QString picked = QSettings().value(kActiveKey).toString();
    const auto it = std::find_if(m_profiles.cbegin(), m_profiles.cend(), [&](const MappingProfile &p) { return p.id == picked; });
    m_active = it == m_profiles.cend() ? 0 : int(it - m_profiles.cbegin());
    endResetModel();
    setReport({});
    for (const QString &w : std::as_const(warnings))
        qCWarning(lcMappings).noquote() << w;
    emit profilesChanged();
    emit mappingsChanged();
}

QStringList InputMappings::profileNames() const
{
    QStringList names;
    for (const MappingProfile &p : m_profiles)
        names << p.name;
    return names;
}

void InputMappings::saveActive() const
{
    QSettings().setValue(kActiveKey, activeProfile().id);
}

void InputMappings::setActiveIndex(int index)
{
    if (index < 0 || index >= m_profiles.size() || index == m_active)
        return;
    beginResetModel();
    m_active = index;
    endResetModel();
    saveActive();
    emit profilesChanged();
    emit mappingsChanged();
}

QVariantList InputMappings::keyRows() const
{
    QVariantList rows;
    for (const Mapping &m : activeProfile().mappings) {
        if (!m.isMidi() && !m.key.isEmpty())
            rows << QVariantMap{{"key", m.key}, {"command", m.command}, {"argument", m.argument}};
    }
    return rows;
}

QVariantList InputMappings::commands() const
{
    QVariantList list;
    for (const QString &name : commandNames())
        list << QVariantMap{{"name", name}, {"title", commandTitle(name)}, {"argument", argumentKind(name)}};
    return list;
}

int InputMappings::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(activeProfile().mappings.size());
}

QVariant InputMappings::data(const QModelIndex &index, int role) const
{
    const QList<Mapping> &rows = activeProfile().mappings;
    if (!index.isValid() || index.row() >= rows.size())
        return {};
    const Mapping &m = rows[index.row()];
    switch (role) {
    case SourceRole: return sourceName(m.source);
    case KeyRole: return m.key;
    case ChannelRole: return m.channel;
    case NumberRole: return m.number;
    case PassRole: return passName(m.pass);
    case CountFromRole: return m.countFrom;
    case CommandRole: return m.command;
    case ArgumentRole: return m.argument;
    default: return {};
    }
}

QHash<int, QByteArray> InputMappings::roleNames() const
{
    return {{SourceRole, "source"}, {KeyRole, "key"},         {ChannelRole, "channel"},
            {NumberRole, "number"}, {PassRole, "pass"},       {CountFromRole, "countFrom"},
            {CommandRole, "command"}, {ArgumentRole, "argument"}};
}

void InputMappings::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}

bool InputMappings::refuse(const QString &why)
{
    setReport(why);
    return false;
}

bool InputMappings::write(const MappingProfiles &next)
{
    Library *lib = library();
    if (!lib)
        return refuse(QStringLiteral("The library isn't open, so the mappings can't be changed."));
    const Library::WriteNow w = lib->setSetting(kSettingKey, profilesToJson(next));
    if (!w.ok()) {
        return refuse(w.busy() ? QStringLiteral("Couldn't save the mappings: the library is in use by another "
                                                "program. Try again.")
                               : QStringLiteral("Couldn't save the mappings: %1").arg(w.error));
    }
    setReport({});
    return true;
}

int InputMappings::addProfile()
{
    QStringList names = profileNames();
    QString name = QStringLiteral("New Profile");
    for (int n = 2; names.contains(name, Qt::CaseInsensitive); ++n)
        name = QStringLiteral("New Profile %1").arg(n);
    MappingProfile p = defaultProfile();
    p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    p.name = name;
    MappingProfiles next = m_profiles;
    next << p;
    if (!write(next))
        return -1;
    m_profiles = next;
    setActiveIndex(int(next.size()) - 1);
    return m_active;
}

int InputMappings::duplicateProfile(int index)
{
    if (index < 0 || index >= m_profiles.size())
        return refuse(QStringLiteral("There's no profile %1.").arg(index + 1)), -1;
    MappingProfile p = m_profiles[index];
    const QStringList names = profileNames();
    QString name = QStringLiteral("%1 Copy").arg(p.name);
    for (int n = 2; names.contains(name, Qt::CaseInsensitive); ++n)
        name = QStringLiteral("%1 Copy %2").arg(p.name).arg(n);
    p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    p.name = name;
    MappingProfiles next = m_profiles;
    next << p;
    if (!write(next))
        return -1;
    m_profiles = next;
    setActiveIndex(int(next.size()) - 1);
    return m_active;
}

bool InputMappings::renameProfile(int index, const QString &name)
{
    if (index < 0 || index >= m_profiles.size())
        return refuse(QStringLiteral("There's no profile %1.").arg(index + 1));
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return refuse(QStringLiteral("A profile needs a name."));
    for (int i = 0; i < m_profiles.size(); ++i) {
        if (i != index && m_profiles[i].name.compare(trimmed, Qt::CaseInsensitive) == 0)
            return refuse(QStringLiteral("There's already a profile named \"%1\".").arg(m_profiles[i].name));
    }
    MappingProfiles next = m_profiles;
    next[index].name = trimmed;
    if (!write(next))
        return false;
    m_profiles = next;
    emit profilesChanged();
    return true;
}

bool InputMappings::removeProfile(int index)
{
    if (index < 0 || index >= m_profiles.size())
        return refuse(QStringLiteral("There's no profile %1.").arg(index + 1));
    if (m_profiles.size() == 1)
        return refuse(QStringLiteral("The last profile can't be removed."));
    MappingProfiles next = m_profiles;
    next.removeAt(index);
    if (!write(next))
        return false;
    const QString activeId = activeProfile().id;
    beginResetModel();
    m_profiles = next;
    const auto it = std::find_if(next.cbegin(), next.cend(), [&](const MappingProfile &p) { return p.id == activeId; });
    m_active = it == next.cend() ? 0 : int(it - next.cbegin());
    endResetModel();
    saveActive();
    emit profilesChanged();
    emit mappingsChanged();
    return true;
}

QString InputMappings::rowProblem(const Mapping &mapping, int row) const
{
    if (QString problem = mappingProblem(mapping); !problem.isEmpty())
        return problem;
    if (!mapping.isMidi()) {
        if (QString problem = reservedKeyProblem(mapping.key); !problem.isEmpty())
            return problem;
    }
    const QList<Mapping> &rows = activeProfile().mappings;
    for (int i = 0; i < rows.size(); ++i) {
        if (i != row && sameTrigger(rows[i], mapping))
            return QStringLiteral("Row %1 already answers that %2.").arg(i + 1).arg(mapping.isMidi() ? "message" : "key");
    }
    return {};
}

bool InputMappings::editRows(const QList<Mapping> &next, const std::function<void()> &announce)
{
    MappingProfiles profiles = m_profiles;
    profiles[m_active].mappings = next;
    if (!write(profiles))
        return false;
    announce();
    emit mappingsChanged();
    return true;
}

int InputMappings::addKeyRow()
{
    Mapping m;
    m.command = QStringLiteral("next_slide");
    QList<Mapping> next = activeProfile().mappings;
    next << m;
    const int row = int(next.size()) - 1;
    const bool ok = editRows(next, [&] {
        beginInsertRows({}, row, row);
        m_profiles[m_active].mappings = next;
        endInsertRows();
    });
    return ok ? row : -1;
}

int InputMappings::addMidiRow()
{
    Mapping m;
    m.source = Source::NoteOn;
    m.number = unusedNote(activeProfile().mappings);
    m.command = QStringLiteral("next_slide");
    QList<Mapping> next = activeProfile().mappings;
    next << m;
    const int row = int(next.size()) - 1;
    const bool ok = editRows(next, [&] {
        beginInsertRows({}, row, row);
        m_profiles[m_active].mappings = next;
        endInsertRows();
    });
    return ok ? row : -1;
}

bool InputMappings::removeRow(int row)
{
    if (row < 0 || row >= rowCount())
        return refuse(QStringLiteral("There's no row %1.").arg(row + 1));
    QList<Mapping> next = activeProfile().mappings;
    next.removeAt(row);
    return editRows(next, [&] {
        beginRemoveRows({}, row, row);
        m_profiles[m_active].mappings = next;
        endRemoveRows();
    });
}

bool InputMappings::setRow(int row, const QVariantMap &fields)
{
    if (row < 0 || row >= rowCount())
        return refuse(QStringLiteral("There's no row %1.").arg(row + 1));
    Mapping m = activeProfile().mappings[row];
    if (fields.contains("source")) {
        const auto source = sourceFromName(fields["source"].toString());
        if (!source)
            return refuse(QStringLiteral("\"%1\" isn't a key or MIDI message.").arg(fields["source"].toString()));
        m.source = *source;
    }
    if (fields.contains("key"))
        m.key = fields["key"].toString();
    if (fields.contains("channel"))
        m.channel = fields["channel"].toInt();
    if (fields.contains("number"))
        m.number = fields["number"].toInt();
    if (fields.contains("pass")) {
        const auto pass = passFromName(fields["pass"].toString());
        if (!pass)
            return refuse(QStringLiteral("\"%1\" isn't a way to pass a number on.").arg(fields["pass"].toString()));
        m.pass = *pass;
    }
    if (fields.contains("countFrom"))
        m.countFrom = fields["countFrom"].toInt();
    if (fields.contains("command"))
        m.command = fields["command"].toString();
    if (fields.contains("argument"))
        m.argument = fields["argument"];

    // A key row has no MIDI fields, and a command keeps only an argument it takes.
    if (!m.isMidi()) {
        m.channel = m.number = m.countFrom = 0;
        m.pass = Pass::None;
    } else {
        m.key.clear();
    }
    const CommandArgument takes = commandArgument(m.command);
    // Another kind of argument: a slide number doesn't carry over as a group key.
    if (takes != commandArgument(activeProfile().mappings[row].command) && !fields.contains("argument"))
        m.argument = {};
    if (m.pass == Pass::ItemAndSlide && m.source != Source::NoteOn)
        m.pass = Pass::None;
    if (m.pass != Pass::None && takes != CommandArgument::SlideIndex && takes != CommandArgument::ItemIndex)
        m.pass = Pass::None;
    if (m.pass != Pass::None || takes == CommandArgument::None)
        m.argument = {};
    else if (!m.argument.isValid())
        m.argument = takes == CommandArgument::GroupKey ? QVariant(QStringLiteral("A")) : QVariant(0);
    if (m.pass == Pass::None)
        m.countFrom = 0;

    if (const QString problem = rowProblem(m, row); !problem.isEmpty())
        return refuse(problem);
    QList<Mapping> next = activeProfile().mappings;
    next[row] = m;
    return editRows(next, [&] {
        m_profiles[m_active].mappings = next;
        emit dataChanged(index(row), index(row));
    });
}

QString InputMappings::keyText(int key, int modifiers)
{
    switch (key) {
    case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Meta: case Qt::Key_Alt:
    case Qt::Key_AltGr: case Qt::Key_CapsLock: case Qt::Key_unknown: case 0:
        return {};
    default:
        break;
    }
    Qt::KeyboardModifiers mods = Qt::KeyboardModifiers(modifiers) & ~Qt::KeypadModifier;
    // Shift with a symbol is the symbol itself: Shift+1 arrives as "!".
    const bool letter = key >= Qt::Key_A && key <= Qt::Key_Z;
    if (!letter && key >= Qt::Key_Space && key <= Qt::Key_AsciiTilde)
        mods &= ~Qt::ShiftModifier;
    return QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
}

void InputMappings::handleMidi(const MidiMessage &message)
{
    const std::optional<CommandCall> call = commandFor(activeProfile(), message);
    if (!call || !m_run)
        return;
    if (!m_run(call->command, call->argument)) {
        const QVariant &arg = call->argument;
        const QString argText = arg.typeId() == QMetaType::QVariantList ? arg.toStringList().join(QLatin1Char(' ')) : arg.toString();
        qCWarning(lcMappings).noquote() << describe(message) << "ran" << call->command << argText << "with nothing to do";
    }
}

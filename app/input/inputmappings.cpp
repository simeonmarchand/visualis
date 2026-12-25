#include "input/inputmappings.h"

#include "library/songlibrary.h"
#include "live/commanditems.h"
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
// The profile this computer uses, stored beside its MIDI inputs (plan 7).
const QString kActiveKey = QStringLiteral("input/profile");
// Whether MIDI cues run on this computer (#384).
const QString kMidiEnabledKey = QStringLiteral("midi/enabled");

using Source = Mapping::Source;
using Pass = Mapping::Pass;

// A key as QKeySequence writes it, so "pgdown" and "PgDown" are one key; "" if it isn't a key.
QString normalizedKey(const QString &key)
{
    return QKeySequence::fromString(key, QKeySequence::PortableText).toString(QKeySequence::PortableText);
}

// Only the stepping commands repeat while a key is held (#579). A repeated toggle, such as black,
// would flicker. A repeated jump would go past the group the operator wanted. Repeating clear or
// start has no use.
bool repeatsWhileHeld(const QString &command)
{
    return command == "next_slide" || command == "prev_slide"
        || command == "next_background" || command == "prev_background";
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

} // namespace

QString InputMappings::reservedKeyProblem(const QString &key)
{
    const QKeySequence seq = QKeySequence::fromString(key, QKeySequence::PortableText);
    if (seq.isEmpty())
        return {};
    if (seq.count() > 1)
        return QStringLiteral("A mapping takes one key, not \"%1\".").arg(key);
    const QKeyCombination combo = seq[0];
    const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
    const Qt::Key k = combo.key();
    // Cmd, which Qt calls Ctrl, is for the menus and the hard-coded keys, such as Cmd+1 to 4.
    if (mods & Qt::ControlModifier)
        return QStringLiteral("Keys with Cmd are kept for the menus.");
    if (mods == Qt::NoModifier && (k == Qt::Key_Return || k == Qt::Key_Enter))
        return QStringLiteral("Return takes the selected item live.");
    if (mods == Qt::NoModifier && (k == Qt::Key_Delete || k == Qt::Key_Backspace))
        return QStringLiteral("Delete removes what you clicked last.");
    if (mods == Qt::AltModifier && (k == Qt::Key_Up || k == Qt::Key_Down))
        return QStringLiteral("Option+Up and Option+Down move the selected item.");
    if (mods == Qt::ShiftModifier && k >= Qt::Key_A && k <= Qt::Key_Z)
        return QStringLiteral("Shift and a letter jump to a group (Settings > Groups).");
    return {};
}

InputMappings::InputMappings(SongLibrary *songs, QObject *parent)
    : QAbstractListModel(parent)
    , m_songs(songs)
    , m_setting(kSettingKey, [this] { read(); })
{
    if (songs) {
        connect(songs, &SongLibrary::libraryChanged, this, &InputMappings::reload);
        // A slide's hot key row names its song and slide, which a rename or an edit can change.
        connect(songs, &SongLibrary::storedSongsChanged, this, [this] {
            for (int row = 0; row < rowCount(); ++row) {
                if (commandArgument(activeProfile().mappings[row].command) == CommandArgument::SongSlide)
                    emit dataChanged(index(row), index(row), {SlideTextRole});
            }
        });
    }
    // Learn mode points at a row, so it ends whenever rows can move: another profile, a reload
    // or a removed row.
    connect(this, &QAbstractItemModel::modelAboutToBeReset, this, &InputMappings::cancelLearn);
    connect(this, &QAbstractItemModel::rowsAboutToBeRemoved, this, &InputMappings::cancelLearn);
    m_midiEnabled = QSettings().value(kMidiEnabledKey, true).toBool();
    // Logged so a missed cue can be traced to MIDI having been left off.
    if (!m_midiEnabled)
        qCInfo(lcMappings) << "MIDI starts off, as it was left at the last quit";
    m_learnTimer.setSingleShot(true);
    m_learnTimer.setInterval(std::chrono::minutes(1));
    connect(&m_learnTimer, &QTimer::timeout, this, [this] {
        cancelLearn();
        setReport(m_skippedBankSelect
                      ? QStringLiteral("Learn stopped after a minute. It skips Bank Select (Control Change 0 and 32), "
                                       "which is all that came; set those on the row by hand.")
                      : QStringLiteral("No MIDI message came in a minute, so Learn stopped. Check the inputs ticked in "
                                       "the MIDI tab."));
    });
    reload();
}

InputMappings *InputMappings::create(QQmlEngine *qml, QJSEngine *)
{
    auto *mappings = new InputMappings(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
    mappings->m_commands = qml->singletonInstance<Commands *>("Visualis.Ui", "Commands");
    mappings->m_items = qml->singletonInstance<CommandItems *>("Visualis.Ui", "CommandItems");
    mappings->m_cueLog = qml->singletonInstance<MidiCueLog *>("Visualis.Ui", "MidiCueLog");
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
    m_setting.forgetProblem();
    read();
}

void InputMappings::read()
{
    std::optional<SavedProfiles> saved = m_setting.read(library(), &profilesFromJson);
    if (!saved)
        return;   // the default profile already stands in
    beginResetModel();
    m_profiles = saved->profiles;
    m_skipped = saved->skipped;
    for (MappingProfile &p : m_profiles)
        dropUnusableKeys(p, &saved->warnings);
    const QString picked = QSettings().value(kActiveKey).toString();
    const auto it = std::find_if(m_profiles.cbegin(), m_profiles.cend(), [&](const MappingProfile &p) { return p.id == picked; });
    m_active = it == m_profiles.cend() ? 0 : int(it - m_profiles.cbegin());
    endResetModel();
    setReport({});
    if (!readProblem().isEmpty())
        qCWarning(lcMappings).noquote() << "The mapping profiles couldn't be read, so the default keys are used:" << readProblem();
    for (const QString &w : std::as_const(saved->warnings))
        qCWarning(lcMappings).noquote() << w;
    emit profilesChanged();
    emit mappingsChanged();
}

void InputMappings::dropUnusableKeys(MappingProfile &profile, QStringList *warnings)
{
    // A library edited by hand or by another version may hold any key. Qt treats two enabled
    // shortcuts on one key as ambiguous and fires neither, so the operator could lose Return or
    // a clicker's keys.
    QStringList seen;
    for (qsizetype i = 0; i < profile.mappings.size(); ++i) {
        Mapping &m = profile.mappings[i];
        if (m.isMidi() || m.key.isEmpty())
            continue;
        const QString key = normalizedKey(m.key);
        const QString why = key.isEmpty() ? QStringLiteral("it isn't a key") : reservedKeyProblem(key);
        if (!why.isEmpty()) {
            *warnings << QStringLiteral("Skipped the key \"%1\" in mapping profile \"%2\": %3").arg(m.key, profile.name, why);
            profile.keptRows << mappingToJson(m);   // written back, never used
            profile.mappings.removeAt(i--);
            continue;
        }
        // A repeat is dropped, not kept, for the reason profilesFromJson gives.
        if (seen.contains(key)) {
            *warnings << QStringLiteral("Dropped the key \"%1\" in mapping profile \"%2\": an earlier row has the same key")
                             .arg(m.key, profile.name);
            profile.mappings.removeAt(i--);
            continue;
        }
        m.key = key;
        seen << key;
    }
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
            rows << QVariantMap{{"key", m.key}, {"command", m.command}, {"argument", m.argument},
                                {"repeats", repeatsWhileHeld(m.command)}};
    }
    return rows;
}

QVariantList InputMappings::commands() const
{
    QVariantList list;
    for (const QString &name : commandNames()) {
        const ArgumentInfo &argument = argumentInfo(commandArgument(name));
        list << QVariantMap{{"name", name}, {"title", commandTitle(name)}, {"argument", argument.name},
                            {"settable", argument.settable}, {"step", canBeStep(name)}};
    }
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
    case AnyNumberRole: return answersAnyNumber(m);
    case PassesRole: {
        QStringList names;
        for (const Pass pass : allowedPasses(m.source, commandArgument(m.command)))
            names << passName(pass);
        return names;
    }
    case SlideTextRole:
        if (const auto slide = songSlideRef(m.argument); slide && commandArgument(m.command) == CommandArgument::SongSlide)
            return songSlideText(*slide);
        return QString();
    default: return {};
    }
}

QString InputMappings::songSlideText(const SongSlideRef &slide) const
{
    const std::optional<Song> song = m_songs ? m_songs->loadSong(slide.song) : std::nullopt;
    if (!song)
        return QStringLiteral("A song that's no longer in the library");
    const Group *g = song->group(slide.group);
    if (!g || slide.index >= g->slides.size())
        return QStringLiteral("A slide that's no longer in \"%1\"").arg(song->title);
    const QString number = QStringLiteral("slide %1").arg(slide.index + 1);
    if (g->label.isEmpty())
        return QStringLiteral("%1: %2").arg(song->title, number);
    return g->slides.size() > 1 ? QStringLiteral("%1: %2, %3").arg(song->title, g->label, number)
                                : QStringLiteral("%1: %2").arg(song->title, g->label);
}

QString InputMappings::describe(const QString &command, const QVariant &argument) const
{
    const std::optional<SongSlideRef> slide = songSlideRef(argument);
    if (slide && commandArgument(command) == CommandArgument::SongSlide)
        return QStringLiteral("%1 (%2)").arg(commandTitle(command), songSlideText(*slide));
    return m_items ? m_items->text(command, argument) : commandText(command, argument);
}

QVariant InputMappings::runs(const QString &command, const QString &item) const
{
    if (!readProblem().isEmpty())
        return {};
    const QUuid id = QUuid::fromString(item);
    return !id.isNull() && std::ranges::any_of(m_profiles, [&](const MappingProfile &p) {
        return std::ranges::any_of(p.mappings, [&](const Mapping &m) {
            return m.command == command && QUuid::fromString(m.argument.toString()) == id;
        });
    });
}

QHash<int, QByteArray> InputMappings::roleNames() const
{
    return {{SourceRole, "source"}, {KeyRole, "key"},         {ChannelRole, "channel"},
            {NumberRole, "number"}, {PassRole, "pass"},       {CountFromRole, "countFrom"},
            {CommandRole, "command"}, {ArgumentRole, "argument"}, {AnyNumberRole, "anyNumber"},
            {PassesRole, "passes"}, {SlideTextRole, "slideText"}};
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
    if (!readProblem().isEmpty()) {
        read();
        return refuse(readProblem().isEmpty()
                          ? QStringLiteral("Your mappings can be read again and are shown now. Make the change again.")
                          : QStringLiteral("Your mappings couldn't be read, so they can't be changed: %1").arg(readProblem()));
    }
    const Library::WriteNow w = lib->setSetting(kSettingKey, profilesToJson(next, m_skipped));
    if (!w.ok()) {
        return refuse(w.busy() ? QStringLiteral("Couldn't save the mappings: the library is in use by another "
                                                "program. Try again.")
                               : QStringLiteral("Couldn't save the mappings: %1").arg(w.error));
    }
    setReport({});
    return true;
}

bool InputMappings::startOver()
{
    using Outcome = GuardedSetting::StartOver::Outcome;
    const GuardedSetting::StartOver result = m_setting.startOver(library(), profilesToJson({defaultProfile()}));
    if (result.outcome == Outcome::Failed)
        return refuse(QStringLiteral("Couldn't start over, so nothing was changed: %1").arg(result.error));
    reload();
    if (result.outcome == Outcome::Changed) {
        return refuse(readProblem().isEmpty()
                          ? QStringLiteral("Your mappings can be read again and are shown now, so nothing was replaced.")
                          : QStringLiteral("Your saved mappings changed in the meantime, so nothing was replaced."));
    }
    saveActive();
    return true;
}

int InputMappings::appendProfile(MappingProfile profile, const QString &baseName)
{
    const QStringList names = profileNames();
    profile.name = baseName;
    for (int n = 2; names.contains(profile.name, Qt::CaseInsensitive); ++n)
        profile.name = QStringLiteral("%1 %2").arg(baseName).arg(n);
    profile.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    MappingProfiles next = m_profiles;
    next << profile;
    if (!write(next))
        return -1;
    m_profiles = next;
    setActiveIndex(int(next.size()) - 1);
    return m_active;
}

int InputMappings::addProfile()
{
    return appendProfile(defaultProfile(), QStringLiteral("New Profile"));
}

int InputMappings::duplicateProfile(int index)
{
    if (index < 0 || index >= m_profiles.size()) {
        refuse(QStringLiteral("There's no profile %1.").arg(index + 1));
        return -1;
    }
    return appendProfile(m_profiles[index], QStringLiteral("%1 Copy").arg(m_profiles[index].name));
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
    if (const int other = conflictingRow(mapping, row); other >= 0)
        return QStringLiteral("Row %1 already answers that %2.").arg(other + 1).arg(mapping.isMidi() ? "message" : "key");
    return {};
}

int InputMappings::conflictingRow(const Mapping &mapping, int except) const
{
    const QList<Mapping> &rows = activeProfile().mappings;
    for (int i = 0; i < rows.size(); ++i) {
        if (i != except && sameTrigger(rows[i], mapping))
            return i;
    }
    return -1;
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

int InputMappings::appendRow(const Mapping &mapping)
{
    QList<Mapping> next = activeProfile().mappings;
    next << mapping;
    const int row = int(next.size()) - 1;
    const bool ok = editRows(next, [&] {
        beginInsertRows({}, row, row);
        m_profiles[m_active].mappings = next;
        endInsertRows();
    });
    return ok ? row : -1;
}

int InputMappings::addKeyRow()
{
    Mapping m;
    m.command = QStringLiteral("next_slide");
    return appendRow(m);
}

int InputMappings::addMidiRow()
{
    Mapping m;
    m.source = Source::NoteOn;
    m.number = unusedNote(activeProfile().mappings);
    m.command = QStringLiteral("next_slide");
    return appendRow(m);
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
    // Settings sends only the field that changed. fitted() adjusts the rest of the row to match.
    Mapping m = activeProfile().mappings[row];
    if (fields.contains("source")) {
        const auto source = sourceFromName(fields["source"].toString());
        if (!source)
            return refuse(QStringLiteral("\"%1\" isn't a key or MIDI message.").arg(fields["source"].toString()));
        m.source = *source;
    }
    if (fields.contains("key"))
        m.key = normalizedKey(fields["key"].toString());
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

    m = fitted(m, activeProfile().mappings[row]);
    // Core has no list of the saved items, so this sets the first one for a command that takes one.
    if (const ArgumentInfo &takes = argumentInfo(commandArgument(m.command));
        m_items && takes.isSavedItem && !m.argument.isValid()) {
        m.argument = m_items->first(takes.name);
        if (!m.argument.isValid())
            return refuse(CommandItems::noneSaved(takes.name));
    }
    return storeRow(row, m);
}

bool InputMappings::storeRow(int row, const Mapping &mapping)
{
    if (const QString problem = rowProblem(mapping, row); !problem.isEmpty())
        return refuse(problem);
    QList<Mapping> next = activeProfile().mappings;
    next[row] = mapping;
    return editRows(next, [&] {
        m_profiles[m_active].mappings = next;
        emit dataChanged(index(row), index(row));
    });
}

int InputMappings::slideHotKeyRow(const SongSlideRef &slide) const
{
    // A row moved to MIDI and back in Settings has no key. It mustn't hide a row whose key works.
    const QList<Mapping> &rows = activeProfile().mappings;
    int keyless = -1;
    for (int i = 0; i < rows.size(); ++i) {
        if (rows[i].isMidi() || commandArgument(rows[i].command) != CommandArgument::SongSlide
            || songSlideRef(rows[i].argument) != slide)
            continue;
        if (!rows[i].key.isEmpty())
            return i;
        if (keyless < 0)
            keyless = i;
    }
    return keyless;
}

QString InputMappings::slideHotKey(const QString &songId, const QString &slideKey) const
{
    const std::optional<SongSlideRef> slide = songSlideRef(QVariantList{songId, slideKey});
    const int row = slide ? slideHotKeyRow(*slide) : -1;
    return row < 0 ? QString() : activeProfile().mappings[row].key;
}

bool InputMappings::setSlideHotKey(const QString &songId, const QString &slideKey, const QString &key)
{
    const std::optional<SongSlideRef> slide = songSlideRef(QVariantList{songId, slideKey});
    if (!slide)
        return refuse(QStringLiteral("That isn't a song's slide, so it can't have a hot key."));
    const int row = slideHotKeyRow(*slide);
    if (key.isEmpty())
        return row < 0 || removeRow(row);
    Mapping m;
    if (row >= 0) {
        m = activeProfile().mappings[row];
    } else {
        m.command = QStringLiteral("goto_song_slide");
        m.argument = songSlideArgument(*slide);
    }
    m.key = normalizedKey(key);
    if (m.key.isEmpty())
        return refuse(QStringLiteral("\"%1\" isn't a key.").arg(key));
    // The slide menu shows no row numbers, so the refusal names the command the key already runs.
    if (const int other = conflictingRow(m, row); other >= 0) {
        const Mapping &o = activeProfile().mappings[other];
        return refuse(QStringLiteral("%1 already runs %2. Choose another key, or change that one in Settings > Mappings.")
                          .arg(m.key, describe(o.command, o.argument)));
    }
    if (row >= 0)
        return storeRow(row, m);
    if (const QString problem = rowProblem(m, -1); !problem.isEmpty())
        return refuse(problem);
    return appendRow(m) >= 0;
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
    // Shift with a symbol arrives as the symbol itself, so Shift+1 arrives as "!".
    const bool letter = key >= Qt::Key_A && key <= Qt::Key_Z;
    if (!letter && key >= Qt::Key_Space && key <= Qt::Key_AsciiTilde)
        mods &= ~Qt::ShiftModifier;
    return QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
}

void InputMappings::handleMidi(const MidiMessage &message)
{
    const CueResult result = respondTo(message);
    // Logged after the cue ran, so the log never holds it up.
    if (m_cueLog)
        m_cueLog->add(message, result.outcome, result.text);
}

InputMappings::CueResult InputMappings::respondTo(const MidiMessage &message)
{
    using Outcome = MidiCueLog::Outcome;
    // Only setRow, not Settings, can make the learning row a key row. Cues then run as usual.
    if (m_learningRow >= 0 && !activeProfile().mappings[m_learningRow].isMidi())
        cancelLearn();
    if (m_learningRow >= 0)
        return learnFrom(message);
    const std::optional<CommandCall> call = commandFor(activeProfile(), message);
    if (!call)
        return {Outcome::NoMapping, canBeMapped(message.kind) ? QStringLiteral("Unmapped") : QStringLiteral("Not a cue")};
    if (!m_midiEnabled)
        return {Outcome::MidiOff, QStringLiteral("MIDI off, so %1 didn't run").arg(describe(call->command, call->argument))};
    // Described after it runs: naming a song slide reads the song from the library.
    const bool ran = m_commands && m_commands->runCue(midiText(message), call->command, call->argument);
    return {ran ? Outcome::Ran : Outcome::NothingToDo, describe(call->command, call->argument)};
}

InputMappings::CueResult InputMappings::learnFrom(const MidiMessage &message)
{
    using Outcome = MidiCueLog::Outcome;
    // The cue sent in learn mode runs no command, so learning Black doesn't black the screen.
    // Learn mode skips a message that no row can match, such as the Note Off after the Note On.
    if (isBankSelect(message)) {
        qCInfo(lcMappings).noquote() << "Learn skipped Bank Select:" << midiText(message);
        m_skippedBankSelect = true;
        return {Outcome::LearnSkipped, QStringLiteral("Learn skipped Bank Select")};
    }
    const std::optional<Mapping> m = learned(activeProfile().mappings[m_learningRow], message);
    if (!m)
        return {Outcome::LearnSkipped, QStringLiteral("Learn skipped it")};
    const int row = m_learningRow;
    setLearningRow(-1);
    // If Learn was left on, the log shows what learn mode did with the cue. A refused cue did nothing.
    if (storeRow(row, *m)) {
        qCInfo(lcMappings).noquote() << "Learned" << midiText(message) << "for row" << row + 1;
        return {Outcome::Learn, QStringLiteral("Learned for row %1").arg(row + 1)};
    }
    const QString why = m_report;
    qCWarning(lcMappings).noquote() << QStringLiteral("Learn for row %1 refused %2: %3").arg(row + 1).arg(midiText(message), why);
    setReport(QStringLiteral("Couldn't learn %1. %2").arg(midiText(message), why));
    return {Outcome::Learn, QStringLiteral("Learn refused it: %1").arg(why)};
}

void InputMappings::setMidiEnabled(bool enabled)
{
    if (m_midiEnabled == enabled)
        return;
    m_midiEnabled = enabled;
    QSettings().setValue(kMidiEnabledKey, enabled);
    // The log entry lets the operator trace a missed cue to MIDI being off at the time.
    qCInfo(lcMappings) << (enabled ? "MIDI turned on" : "MIDI turned off");
    emit midiEnabledChanged();
}

bool InputMappings::learn(int row)
{
    if (row < 0 || row >= rowCount())
        return refuse(QStringLiteral("There's no row %1.").arg(row + 1));
    if (!activeProfile().mappings[row].isMidi())
        return refuse(QStringLiteral("Learn is for MIDI rows. For a key row, click its key, then press the key."));
    setReport({});
    m_skippedBankSelect = false;
    setLearningRow(row);
    return true;
}

void InputMappings::cancelLearn()
{
    setLearningRow(-1);
}

void InputMappings::setLearningRow(int row)
{
    if (row >= 0)
        m_learnTimer.start();
    else
        m_learnTimer.stop();
    if (m_learningRow != row) {
        m_learningRow = row;
        emit learningChanged();
    }
}

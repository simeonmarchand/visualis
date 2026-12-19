#include "input/mappingprofile.h"

#include "live/commands.h"
#include "song/slidelist.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace visualis {

namespace {

using Kind = MidiMessage::Kind;
using Source = Mapping::Source;
using Pass = Mapping::Pass;

// The row source that matches a message of this kind, or nothing for a kind that no row matches.
std::optional<Source> sourceOf(Kind kind)
{
    switch (kind) {
    case Kind::NoteOn: return Source::NoteOn;
    case Kind::ProgramChange: return Source::ProgramChange;
    case Kind::ControlChange: return Source::ControlChange;
    case Kind::NoteOff: case Kind::PolyPressure: case Kind::ChannelPressure: case Kind::PitchBend:
        return std::nullopt;
    }
    return std::nullopt;
}

bool answers(Source source, Kind kind)
{
    return sourceOf(kind) == source;
}

// How closely the row matches the message. 0 is the closest, and -1 is no match.
int matchRank(const Mapping &m, const MidiMessage &message)
{
    if (!answers(m.source, message.kind))
        return -1;
    if (m.channel != 0 && m.channel != message.channel)
        return -1;
    if (!answersAnyNumber(m) && m.number != message.data1)
        return -1;
    if (m.source == Source::ControlChange && m.pass == Pass::None && message.data2 == 0)
        return -1;
    return (answersAnyNumber(m) ? 2 : 0) + (m.channel == 0 ? 1 : 0);
}

std::optional<CommandCall> callFor(const Mapping &m, const MidiMessage &message)
{
    switch (m.pass) {
    case Pass::None:
        return CommandCall{m.command, m.argument};
    case Pass::Number: {
        const int value = (m.source == Source::ControlChange ? message.data2 : message.data1) - m.countFrom;
        if (value < 0)
            return std::nullopt;
        return CommandCall{m.command, value};
    }
    case Pass::ItemAndSlide: {
        const int item = message.data1 - m.countFrom;
        const int slide = message.data2 - 1;   // velocity 0 is a Note Off, so 1 is the first slide
        if (item < 0 || slide < 0)
            return std::nullopt;
        return CommandCall{m.command, QVariantList{item, slide}};
    }
    }
    return std::nullopt;
}

const QList<std::pair<Source, QString>> kSources = {
    {Source::Key, "key"},
    {Source::NoteOn, "note_on"},
    {Source::ProgramChange, "program_change"},
    {Source::ControlChange, "control_change"},
};
const QList<std::pair<Pass, QString>> kPasses = {
    {Pass::None, ""},
    {Pass::Number, "number"},
    {Pass::ItemAndSlide, "item_and_slide"},
};

template<typename E>
QString nameOf(const QList<std::pair<E, QString>> &names, E value)
{
    for (const auto &[v, name] : names) {
        if (v == value)
            return name;
    }
    return {};
}

template<typename E>
std::optional<E> valueOf(const QList<std::pair<E, QString>> &names, const QString &name)
{
    for (const auto &[v, n] : names) {
        if (n == name)
            return v;
    }
    return std::nullopt;
}

bool isIndex(const QVariant &v)
{
    bool ok = false;
    return v.typeId() != QMetaType::QString && v.toInt(&ok) >= 0 && ok;
}

// [song id, slide key] as a slide's hot key stores them (#532): a song id without braces and a
// key as slideKey() writes it, so LiveState can match them as they are.
bool isSongSlide(const QVariant &v)
{
    if (v.typeId() != QMetaType::QVariantList)
        return false;
    const QVariantList parts = v.toList();
    if (parts.size() != 2)
        return false;
    const QString song = parts[0].toString();
    const QString key = parts[1].toString();
    const qsizetype slash = key.indexOf(QLatin1Char('/'));
    bool ok = false;
    const int index = QStringView(key).mid(slash + 1).toInt(&ok);
    return !QUuid::fromString(song).isNull() && QUuid::fromString(song).toString(QUuid::WithoutBraces) == song
           && slash > 0 && ok && index >= 0 && slideKey(QUuid::fromString(QStringView(key).left(slash)), index) == key;
}

QString argumentProblem(const Mapping &m)
{
    if (m.pass != Pass::None)
        return {};
    switch (commandArgument(m.command)) {
    case CommandArgument::None:
        return {};
    case CommandArgument::SlideIndex:
        return isIndex(m.argument) ? QString() : QStringLiteral("Go to Slide needs a slide number.");
    case CommandArgument::ItemIndex:
        return isIndex(m.argument) ? QString() : QStringLiteral("Go to Item needs an item number.");
    case CommandArgument::GroupKey: {
        const QString key = m.argument.toString();
        return key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z' ? QString()
                                                                 : QStringLiteral("Go to Group needs a hot key, A to Z.");
    }
    case CommandArgument::SongSlide:
        return isSongSlide(m.argument) ? QString()
                                       : QStringLiteral("Go to Song Slide is set from the slide: right-click it in Show, "
                                                        "then choose Hot Key….");
    }
    return {};
}

QJsonValue argumentToJson(const QVariant &argument)
{
    return argument.isValid() ? QJsonValue::fromVariant(argument) : QJsonValue();
}

// A whole number as an int, so a row read back equals the row saved.
QVariant argumentFromJson(const QJsonValue &v)
{
    if (v.isDouble() && v.toDouble() == double(v.toInt()))
        return v.toInt();
    if (v.isString())
        return v.toString();
    if (v.isUndefined() || v.isNull())
        return {};
    return v.toVariant();   // anything else fails mappingProblem
}


// The row, or why it can't be read.
std::optional<Mapping> mappingFromJson(const QJsonObject &o, QString *why)
{
    Mapping m;
    m.command = o["command"].toString();
    if (o.contains("midi")) {
        const auto source = sourceFromName(o["midi"].toString());
        if (!source || *source == Source::Key) {
            *why = QStringLiteral("\"%1\" isn't a MIDI message Visualis maps").arg(o["midi"].toString());
            return std::nullopt;
        }
        m.source = *source;
        m.channel = o["channel"].toInt(0);
        m.number = o["number"].toInt(0);
        if (o.contains("pass")) {
            const auto pass = passFromName(o["pass"].toString());
            if (!pass) {
                *why = QStringLiteral("\"%1\" isn't a way to pass a number on").arg(o["pass"].toString());
                return std::nullopt;
            }
            m.pass = *pass;
            m.countFrom = o["countFrom"].toInt(0);
        }
    } else {
        m.key = o["key"].toString();
    }
    m.argument = argumentFromJson(o["argument"]);
    if (const QString problem = mappingProblem(m); !problem.isEmpty()) {
        *why = problem;
        return std::nullopt;
    }
    return fitted(m, m);   // zeroes the fields the row doesn't use, so it reads back as saved
}

} // namespace

QString sourceName(Mapping::Source source) { return nameOf(kSources, source); }
std::optional<Mapping::Source> sourceFromName(const QString &name) { return valueOf(kSources, name); }
QString passName(Mapping::Pass pass) { return nameOf(kPasses, pass); }
std::optional<Mapping::Pass> passFromName(const QString &name) { return valueOf(kPasses, name); }

MappingProfile defaultProfile()
{
    const QList<std::pair<QString, QString>> keys = {
        // Clickers send Page Down and Page Up.
        {"Right", "next_slide"}, {"Down", "next_slide"}, {"Space", "next_slide"}, {"PgDown", "next_slide"},
        {"Left", "prev_slide"},  {"Up", "prev_slide"},   {"PgUp", "prev_slide"},
        {"C", "clear_text"},
        {"B", "clear_background"},
        {"Esc", "clear_all"},   // the panic key
        // The blank button on clickers often sends a period. F12 is ProPresenter's logo key, and a
        // Mac sends it only with Fn held, so L works too.
        {".", "black"},
        {"F12", "logo"}, {"L", "logo"},
    };
    MappingProfile p{QStringLiteral("default"), QStringLiteral("Default"), {}};
    for (const auto &[key, command] : keys) {
        Mapping m;
        m.key = key;
        m.command = command;
        p.mappings << m;
    }
    return p;
}

bool answersAnyNumber(const Mapping &m)
{
    return m.pass != Pass::None && m.source != Source::ControlChange;
}

QList<Mapping::Pass> allowedPasses(Mapping::Source source, CommandArgument argument)
{
    QList<Pass> passes{Pass::None};
    if (source == Source::Key)
        return passes;
    if (argument == CommandArgument::SlideIndex || argument == CommandArgument::ItemIndex)
        passes << Pass::Number;
    if (source == Source::NoteOn && argument == CommandArgument::ItemIndex)
        passes << Pass::ItemAndSlide;
    return passes;
}

Mapping fitted(Mapping m, const Mapping &before)
{
    const CommandArgument takes = commandArgument(m.command);
    if (m.isMidi()) {
        m.key.clear();
    } else {
        m.channel = 0;
        m.number = 0;
    }
    const QList<Pass> passes = allowedPasses(m.source, takes);
    if (!passes.contains(m.pass))
        m.pass = m.pass == Pass::ItemAndSlide && passes.contains(Pass::Number) ? Pass::Number : Pass::None;
    if (m.pass == Pass::None)
        m.countFrom = 0;
    if (answersAnyNumber(m))
        m.number = 0;
    if (m.pass != Pass::None || takes == CommandArgument::None) {
        m.argument = {};
    } else {
        // A slide number doesn't carry over as a group key or an item.
        if (takes != commandArgument(before.command) && m.argument == before.argument)
            m.argument = {};
        // A song's slide can't be supplied: the slide's own menu sets it.
        if (!m.argument.isValid() && takes != CommandArgument::SongSlide)
            m.argument = takes == CommandArgument::GroupKey ? QVariant(QStringLiteral("A")) : QVariant(0);
    }
    return m;
}

QString mappingProblem(const Mapping &m)
{
    if (commandTitle(m.command).isEmpty())
        return m.command.isEmpty() ? QStringLiteral("Choose a command.")
                                   : QStringLiteral("\"%1\" isn't a command.").arg(m.command);
    if (m.isMidi()) {
        if (m.channel < 0 || m.channel > 16)
            return QStringLiteral("A MIDI channel is 1 to 16.");
        if (m.number < 0 || m.number > 127)
            return QStringLiteral("A MIDI note, program or controller number is 0 to 127.");
        if (m.countFrom != 0 && m.countFrom != 1)
            return QStringLiteral("Numbers count from 0 or 1.");
    }
    if (!allowedPasses(m.source, commandArgument(m.command)).contains(m.pass)) {
        if (!m.isMidi())
            return QStringLiteral("Only a MIDI row can pass a number on.");
        return m.pass == Pass::ItemAndSlide
                   ? QStringLiteral("Only a Note On row for Go to Item takes the item and slide from the message.")
                   : QStringLiteral("Only Go to Slide and Go to Item take a number from the message.");
    }
    return argumentProblem(m);
}

bool sameTrigger(const Mapping &a, const Mapping &b)
{
    if (a.source != b.source)
        return false;
    if (!a.isMidi())
        return !a.key.isEmpty() && a.key == b.key;
    if (a.channel != b.channel || answersAnyNumber(a) != answersAnyNumber(b))
        return false;
    return answersAnyNumber(a) || a.number == b.number;
}

bool canBeMapped(Kind kind)
{
    return sourceOf(kind).has_value();
}

bool isBankSelect(const MidiMessage &message)
{
    return message.kind == Kind::ControlChange && (message.data1 == 0 || message.data1 == 32);
}

std::optional<Mapping> learned(const Mapping &row, const MidiMessage &message)
{
    const std::optional<Source> source = sourceOf(message.kind);
    if (!row.isMidi() || !source)
        return std::nullopt;
    if (isBankSelect(message))
        return std::nullopt;
    Mapping m = row;
    m.source = *source;
    m.channel = message.channel;
    m.number = message.data1;
    return fitted(m, row);
}

std::optional<CommandCall> commandFor(const MappingProfile &profile, const MidiMessage &message)
{
    const Mapping *best = nullptr;
    int bestRank = -1;
    for (const Mapping &m : profile.mappings) {
        const int rank = matchRank(m, message);
        if (rank >= 0 && (!best || rank < bestRank)) {
            best = &m;
            bestRank = rank;
        }
    }
    return best ? callFor(*best, message) : std::nullopt;
}

QJsonObject mappingToJson(const Mapping &m)
{
    QJsonObject o;
    if (m.isMidi()) {
        o["midi"] = sourceName(m.source);
        if (m.channel != 0)
            o["channel"] = m.channel;
        if (!answersAnyNumber(m))
            o["number"] = m.number;
        if (m.pass != Pass::None) {
            o["pass"] = passName(m.pass);
            if (m.countFrom != 0)
                o["countFrom"] = m.countFrom;
        }
    } else {
        o["key"] = m.key;
    }
    o["command"] = m.command;
    if (m.argument.isValid() && m.pass == Pass::None)
        o["argument"] = argumentToJson(m.argument);
    return o;
}

QString profilesToJson(const MappingProfiles &profiles)
{
    QJsonArray list;
    for (const MappingProfile &p : profiles) {
        QJsonArray rows;
        for (const Mapping &m : p.mappings)
            rows << mappingToJson(m);
        for (const QJsonObject &kept : p.keptRows)
            rows << kept;
        list << QJsonObject{{"id", p.id}, {"name", p.name}, {"mappings", rows}};
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"profiles", list}}).toJson(QJsonDocument::Compact));
}

MappingProfiles profilesFromJson(const QString &json, QStringList *warnings)
{
    const auto warn = [&](const QString &w) {
        if (warnings)
            *warnings << w;
    };
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (!doc.isObject() || !doc.object()["profiles"].isArray()) {
        warn(QStringLiteral("The mapping profiles couldn't be read, so the default profile is used: %1")
                 .arg(error.error != QJsonParseError::NoError ? error.errorString() : QStringLiteral("no profile list")));
        return {defaultProfile()};
    }
    MappingProfiles profiles;
    QStringList ids;
    for (const QJsonValue &pv : doc.object()["profiles"].toArray()) {
        const QJsonObject po = pv.toObject();
        MappingProfile p{po["id"].toString(), po["name"].toString().trimmed(), {}};
        if (p.id.isEmpty() || ids.contains(p.id)) {
            warn(QStringLiteral("Skipped mapping profile \"%1\": it has no id, or the id of another profile.").arg(p.name));
            continue;
        }
        if (p.name.isEmpty())
            p.name = QStringLiteral("Unnamed");
        const QJsonArray rows = po["mappings"].toArray();
        for (qsizetype i = 0; i < rows.size(); ++i) {
            QString why;
            const std::optional<Mapping> m = mappingFromJson(rows[i].toObject(), &why);
            if (!why.isEmpty()) {
                warn(QStringLiteral("Skipped row %1 of mapping profile \"%2\": %3").arg(i + 1).arg(p.name, why));
                p.keptRows << rows[i].toObject();
                continue;
            }
            // Dropped, not kept: a repeat is dead under these matching rules, and kept it would
            // start to run once the operator removed the row it repeats.
            if (std::any_of(p.mappings.cbegin(), p.mappings.cend(), [&](const Mapping &o) { return sameTrigger(o, *m); })) {
                warn(QStringLiteral("Dropped row %1 of mapping profile \"%2\": an earlier row has the same trigger")
                         .arg(i + 1).arg(p.name));
                continue;
            }
            p.mappings << *m;
        }
        ids << p.id;
        profiles << p;
    }
    if (profiles.isEmpty()) {
        warn(QStringLiteral("The library has no mapping profile, so the default profile is used."));
        return {defaultProfile()};
    }
    return profiles;
}

} // namespace visualis

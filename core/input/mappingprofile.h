#pragma once

#include "live/commands.h"
#include "midi/midimessage.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <optional>

namespace visualis {

// One row of a mapping profile (#381). It holds a key or a MIDI message and the operator command it
// runs, from core/live/commands.h.
struct Mapping
{
    enum class Source { Key, NoteOn, ProgramChange, ControlChange };
    // Where the command's argument comes from. With None it's `argument`. With Number it's the
    // note or program number, or a control change's value. ItemAndSlide is ProPresenter's slide
    // controls, which Playback's ProPresenter cues use. A Note On's note picks the service item
    // and its velocity picks the slide (velocity 1 is the first), for goto_item.
    enum class Pass { None, Number, ItemAndSlide };

    Source source = Source::Key;
    QString key;        // Source::Key: a QKeySequence in portable text, e.g. "PgDown"; "" for none yet
    int channel = 0;    // MIDI: 1 to 16, or 0 for any channel
    int number = 0;     // MIDI: the note, program or controller number. A Note On or Program
                        // Change row with a pass matches any number, so this is unused there.
    Pass pass = Pass::None;
    // With a pass, the MIDI value that means the first item or slide, either 0 or 1. With
    // ItemAndSlide it's for the item only: a Note On with velocity 0 is a Note Off, so velocity 1
    // is always the first slide.
    int countFrom = 0;
    QString command;
    QVariant argument;  // the command's argument with Pass::None, as commands.h takes it

    bool isMidi() const { return source != Source::Key; }
    friend bool operator==(const Mapping &, const Mapping &) = default;
};

// A named set of mappings. The library holds any number. Each computer picks which one it uses.
struct MappingProfile
{
    QString id;
    QString name;
    QList<Mapping> mappings;
    // Rows this version can't use. A newer version sharing the library may have written them, so
    // they're written back and never run. A row profilesFromJson can't read is kept as the
    // library had it; a key row dropped for its key is kept as this version reads it. A row
    // that only repeats an earlier row's trigger isn't kept.
    QJsonArray keptRows;

    bool hasMidi() const
    {
        return std::any_of(mappings.cbegin(), mappings.cend(), [](const Mapping &m) { return m.isMidi(); });
    }

    friend bool operator==(const MappingProfile &, const MappingProfile &) = default;
};

using MappingProfiles = QList<MappingProfile>;

// The names the library's JSON and Settings use: "key", "note_on", "program_change" and
// "control_change"; "", "number" and "item_and_slide".
QString sourceName(Mapping::Source source);
std::optional<Mapping::Source> sourceFromName(const QString &name);
QString passName(Mapping::Pass pass);
std::optional<Mapping::Pass> passFromName(const QString &name);

// The profile a library starts with. It has the keys Visualis had before #381 and no MIDI rows.
MappingProfile defaultProfile();

// Whether the row answers every note or program number, which a Note On or Program Change row
// with a pass does. A control change row always has its controller number and passes its value.
bool answersAnyNumber(const Mapping &mapping);

// The passes a row from `source` can use for a command that takes `argument`. Every row can use
// Pass::None. Only Go to Slide and Go to Item take a number, and only a Note On row for Go to
// Item takes the item and the slide.
QList<Mapping::Pass> allowedPasses(Mapping::Source source, CommandArgument argument);

// `edited` made into a row that can be used, so changing one field in Settings never leaves a
// row refused for a field the operator didn't touch. `before` is the row before the edit. A key
// row loses its MIDI fields and a MIDI row loses its key. A pass the row can't use falls back to
// Pass::Number, then Pass::None. An argument the command doesn't take is dropped, and one of a
// different kind than before is reset. A missing argument becomes slide 1, item 1 or group A. A
// missing song slide or saved item, such as a prop, stays missing, so the row is refused. Only a slide's Hot
// Key… sets a song slide (#532), and the app picks the first saved item.
// A field the row doesn't use is zeroed.
Mapping fitted(Mapping edited, const Mapping &before);

// Why the row can't be used, for Settings to show; "" when it can. A key row with no key yet is
// valid. It does nothing until the operator gives it a key.
QString mappingProblem(const Mapping &mapping);

// Whether the two rows answer the same key or message, so a profile can't hold both.
bool sameTrigger(const Mapping &a, const Mapping &b);

// `row` changed to match `message`, for learn mode (#382). The row takes its message, channel
// and number from `message`, then is fitted as a Settings edit is. Learn mode doesn't learn the
// velocity or value. A row with a pass keeps it if the new message can pass a number. Returns
// nothing for a message that no row matches, such as a Note Off, or for a key row. Bank Select
// (Control Change 0 and 32) returns nothing too: it comes just before a Program Change.
std::optional<Mapping> learned(const Mapping &row, const MidiMessage &message);

// Whether the message is Bank Select (Control Change 0 or 32), which Ableton and some hardware send
// just before a Program Change.
bool isBankSelect(const MidiMessage &message);

// Whether a row can match a message of this kind: Note On, Program Change or Control Change.
bool canBeMapped(MidiMessage::Kind kind);

// What a MIDI row matching a message runs.
struct CommandCall
{
    QString command;
    QVariant argument;
    friend bool operator==(const CommandCall &, const CommandCall &) = default;
};

// The command the profile runs for a MIDI message, or nothing. Only Note On, Program Change and
// Control Change messages run commands. A control change runs a row with no pass only when its
// value isn't 0, so a button that sends 127 on press and 0 on release runs once. When several
// rows match, the most specific wins: a set number before a pass, then a set channel before any.
// A pass value below countFrom runs nothing.
std::optional<CommandCall> commandFor(const MappingProfile &profile, const MidiMessage &message);

// One row as profilesToJson writes it.
QJsonObject mappingToJson(const Mapping &mapping);

// As stored in the library's settings: {"profiles": [{"id", "name", "mappings": [...]}]}.
QString profilesToJson(const MappingProfiles &profiles, const QJsonArray &skipped = {});

// The mapping profiles as the library stores them. A default-constructed one describes a library that has
// never saved any.
struct SavedProfiles
{
    MappingProfiles profiles{defaultProfile()};   // never empty
    // Profiles that can't be used. Such a profile has no id, has an earlier profile's id, or has rows that
    // aren't a list. profilesToJson writes them back, so an edit never loses them.
    QJsonArray skipped;
    QStringList warnings;   // what was skipped or dropped
    // Why none of the stored text can be used. `profiles` then holds the default profile. Saving it would
    // overwrite the stored text.
    QString error;
};
// Skips a row that can't be used, a row that answers the same trigger as an earlier row, and a profile
// that can't be used. Each one gets a warning. An empty list gives the default profile.
SavedProfiles profilesFromJson(const QString &json);

} // namespace visualis

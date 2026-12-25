#pragma once

#include "song/slidelist.h"

#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <optional>

namespace visualis {

class LiveState;
struct StepRun;

// Every operator action by name (plan 5.8). Keys, clicks, and later MIDI all run these, so
// there's one place to log them and, later, to switch external input off.
//
//   next_slide, prev_slide, goto_slide (arg: 0-based index),
//   goto_group (arg: a hot key letter; see LiveState::goToGroupWithHotKey),
//   goto_item (arg: the 0-based item index in the live service, or [item, slide] to land
//              on a slide other than the first, as a slide tile click does),
//   goto_song_slide (arg: [song id, slide key], a slide's hot key (#532); see
//              LiveState::goToSongSlide),
//   play_pause_slides (#377, pauses the live item's slide timer or starts it again; see
//              LiveState::toggleSlideTimer),
//   clear_text, clear_background, show_background, clear_lower_third, clear_all,
//   fade_background, play_pause_background (#361, see LiveState::fadeBackground and
//              LiveState::toggleBackgroundPaused; on a still in a playlist, play_pause_background
//              stops or starts its time (#574), and on any other still it changes nothing visible),
//   mute_background (#506, see LiveState::toggleBackgroundMuted),
//   next_background, prev_background (#423, step through the playlist the background was started
//              from; see LiveState::stepBackground),
//   toggle_prop (arg: the prop's id in the saved list; puts it up or takes it off), clear_props (#376, see
//              PropState),
//   show_stage_message (arg: the message's id in the saved list), clear_stage_message (#373),
//   start_stage_timer (arg: the timer's id in the saved list), pause_stage_timer (pauses or resumes),
//              restart_stage_timer, clear_stage_timer (#372, see StageTimerState),
//   black, logo (#360, each toggles through LiveState::goToBlack or goToLogo)
//
// These have one definite result, for a macro (#428), and also work from a key or a cue:
//   set_background (arg: a media id or "#RRGGBB"; see LiveState::pickBackground),
//   set_stage_layout (arg: the stage template's id; see LiveState::chooseStageLayout),
//   show_prop, hide_prop (arg: the prop's id in the saved list),
//   show_black, show_logo, uncover (see LiveState::setCover)
//   run_macro (arg: the macro's id in the saved list; see runMacro in macro.h)
//
// Returns false for an unknown name, a missing argument, or a command with nothing to do
// (the last slide's next_slide, logo with no logo set, next_background with no playlist,
// play_pause_slides on an item with no slide timer, a stage timer command that changes nothing, or
// show_black when the screen is black already).
//
// `ran`, if given, gets what each step of run_macro did.
bool runCommand(LiveState &live, const QString &name, const QVariant &arg = {}, QList<StepRun> *ran = nullptr);

QStringList commandNames();

// goto_song_slide's argument, [song id, slide key], as the mapping profile stores it.
QVariant songSlideArgument(const SongSlideRef &slide);
// The song slide an argument names, or nothing if it names none.
std::optional<SongSlideRef> songSlideRef(const QVariant &arg);

// What a command's argument is, so Settings (#381) can offer the right field.
enum class CommandArgument {
    None, SlideIndex, ItemIndex, GroupKey, SongSlide, StageMessage, StageTimer, Prop, Background, StageLayout, Macro
};
CommandArgument commandArgument(const QString &name);
struct ArgumentInfo {
    CommandArgument kind;
    QString name;       // in QML, such as "slide" or "stage_message"; "" for None
    QString noun;       // what the operator calls the item in the library it names, or "" when it names none
    bool isSavedItem;   // whether it's picked from one of the library's saved lists (CommandItems)
    // Whether Settings can fill it in. It can't pick a song's slide, which the slide's own menu sets (#532). The
    // menu in Settings offers such a command only on a row that already has it.
    bool settable;
};
const ArgumentInfo &argumentInfo(CommandArgument kind);
// The kind with this ArgumentInfo::name, or None.
CommandArgument commandArgumentFromName(const QString &name);
// What a new mapping row or macro step starts with: slide 1, item 1, group A or black. Nothing for a song slide,
// or for a saved item, whose list only the app knows.
QVariant defaultArgument(CommandArgument kind);
// Why the command can't take this argument, for the operator, or "". It doesn't check whether the library
// has what the argument names.
QString argumentProblem(const QString &name, const QVariant &arg);
// An argument as a mapping row or a macro step stores it. A whole number reads back as an int, so what's read
// equals what was saved.
QJsonValue argumentToJson(const QVariant &argument);
QVariant argumentFromJson(const QJsonValue &v);
// Whether the command can be a step of a macro (#428). A macro sets how things should be, so a command that
// toggles can't. Neither can run_macro, so a macro never starts another, nor goto_song_slide, which is set
// from a slide's own menu.
bool canBeStep(const QString &name);
// The command's name as the operator reads it, such as "Next Slide"; "" for an unknown name.
QString commandTitle(const QString &name);
// The command and its argument as the operator reads them, such as "Go to Slide 3". Slides
// and items count from 1, as the Mappings pane shows them.
QString commandText(const QString &name, const QVariant &arg);
// The command's name and argument as stored, such as "goto_slide 2", for grepping the app log.
QString commandCode(const QString &name, const QVariant &arg);

} // namespace visualis

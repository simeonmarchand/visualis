#pragma once

#include "live/savedlist.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QUuid>
#include <QVariant>

#include <optional>

namespace visualis {

class LiveState;

inline constexpr int kMaxMacroNameLength = 100;
inline constexpr int kMaxMacroSteps = 20;

// One command of a macro, with its argument in the form that commands.h takes. A command that canBeStep refuses
// is from a newer version or a library edited by hand. The macro keeps it and never runs it.
struct MacroStep {
    QString command;
    QVariant argument;
    QJsonObject extra;   // the stored step's fields that this version doesn't know

    // The media file that a set_background step shows. It's null for a color and for any other command.
    QUuid backgroundAsset() const;

    bool operator==(const MacroStep &) const = default;
};

// One macro in the library's saved list (GLOSSARY.md "Macro", #428). One click, key or cue runs all its commands
// in order.
struct Macro {
    QUuid id;
    QString name;
    QList<MacroStep> steps;
    QJsonObject extra;   // the stored entry's fields that this version doesn't know

    bool operator==(const Macro &) const = default;
};

using MacroList = QList<Macro>;

// The library setting that holds the list.
inline const QString kMacrosSetting = QStringLiteral("macros");

// What one step did when its macro ran.
struct StepRun {
    MacroStep step;
    bool did = false;   // false when the step had nothing to do or can't run
};

// Runs every step in order, in one turn of the event loop, so the outputs never draw a state between two steps.
// LiveState sends changed() once, after the last step (see LiveState::Batch). A slide or background that changes
// twice makes one transition. If a step has nothing to do, the other steps still run.
QList<StepRun> runMacro(LiveState &live, const Macro &macro);

// The step as the operator reads it, such as "Go to Slide 3".
QString stepText(const MacroStep &step);
// Tells the operator why the macro can't be saved. Returns "" if it can. A macro needs a name and 1 to 20 steps,
// and each step needs its argument. A step that can't run here doesn't prevent the save.
QString macroProblem(const Macro &macro);

QJsonObject macroToJson(const Macro &macro);
// Returns nothing for an entry with no id, no name, too many or too few steps, or an invalid step. It accepts a
// step without its argument, so the operator can complete it. `problem` receives what was wrong.
std::optional<Macro> macroFromJson(const QJsonValue &json, QString *problem);

// The saved list of macros, for savedlist.h and savedliststore.h.
const SavedListKind<Macro> &savedMacros();

} // namespace visualis

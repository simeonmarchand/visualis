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

// One command of a macro, with its argument as commands.h takes it. A command that canBeStep refuses is
// from a newer version or a library edited by hand. It's kept and never runs.
struct MacroStep {
    QString command;
    QVariant argument;
    QJsonObject extra;   // the stored step's fields that this version doesn't know

    // The media file a set_background step shows, or null for a color and for any other command.
    QUuid backgroundAsset() const;

    bool operator==(const MacroStep &) const = default;
};

// One macro in the library's saved list (GLOSSARY.md "Macro", #428): commands that run together, in order,
// from one click, key or cue.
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
// LiveState sends changed() once, after the last step (LiveState::Batch), so a slide or background changed twice
// makes one transition. A step with nothing to do doesn't stop the others.
QList<StepRun> runMacro(LiveState &live, const Macro &macro);

// The step as the operator reads it, such as "Go to Slide 3".
QString stepText(const MacroStep &step);
// Tells the operator why the macro can't be saved, or "" if it can. It needs a name, and 1 to 20 steps that
// each have their argument. A step that can't run here doesn't count against it.
QString macroProblem(const Macro &macro);

QJsonObject macroToJson(const Macro &macro);
// Returns nothing for an entry with no id, no name, too many or too few steps, or a step that isn't one. A step
// without its argument is read, so the operator can complete it. `problem` says what was wrong.
std::optional<Macro> macroFromJson(const QJsonValue &json, QString *problem);

// The saved list of macros, for savedlist.h and savedliststore.h.
const SavedListKind<Macro> &savedMacros();

} // namespace visualis

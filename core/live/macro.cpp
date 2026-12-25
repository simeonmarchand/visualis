#include "live/macro.h"

#include "live/commands.h"
#include "live/livestate.h"

namespace visualis {

namespace {

// Returns what's wrong with the macro, apart from its steps' arguments.
QString shapeProblem(const Macro &macro)
{
    if (macro.name.trimmed().isEmpty() || macro.name.size() > kMaxMacroNameLength)
        return QStringLiteral("it needs a name, up to %1 characters").arg(kMaxMacroNameLength);
    if (macro.steps.isEmpty() || macro.steps.size() > kMaxMacroSteps)
        return QStringLiteral("it needs 1 to %1 steps").arg(kMaxMacroSteps);
    return {};
}

} // namespace

QUuid MacroStep::backgroundAsset() const
{
    return commandArgument(command) == CommandArgument::Background ? QUuid::fromString(argument.toString()) : QUuid();
}

QList<StepRun> runMacro(LiveState &live, const Macro &macro)
{
    const LiveState::Batch batch(live);
    QList<StepRun> ran;
    for (const MacroStep &step : macro.steps)
        ran << StepRun{step, canBeStep(step.command) && runCommand(live, step.command, step.argument)};
    return ran;
}

QString stepText(const MacroStep &step)
{
    if (commandTitle(step.command).isEmpty())
        return QStringLiteral("A step from a newer version");
    const QString text = commandText(step.command, step.argument);
    return canBeStep(step.command) ? text : QStringLiteral("%1 (can't be in a macro)").arg(text);
}

QString macroProblem(const Macro &macro)
{
    if (const QString why = shapeProblem(macro); !why.isEmpty())
        return why;
    for (qsizetype i = 0; i < macro.steps.size(); ++i) {
        const MacroStep &step = macro.steps[i];
        if (step.command.isEmpty())
            return QStringLiteral("step %1: choose a command").arg(i + 1);
        if (!canBeStep(step.command))
            continue;
        if (QString why = argumentProblem(step.command, step.argument); !why.isEmpty()) {
            if (why.endsWith(QLatin1Char('.')))
                why.chop(1);
            return QStringLiteral("step %1: %2").arg(i + 1).arg(why);
        }
    }
    return {};
}

QJsonObject macroToJson(const Macro &macro)
{
    QJsonArray steps;
    for (const MacroStep &step : macro.steps) {
        QJsonObject o = step.extra;
        o["command"] = step.command;
        if (step.argument.isValid())
            o["argument"] = argumentToJson(step.argument);
        steps.append(o);
    }
    QJsonObject o = macro.extra;
    o["id"] = macro.id.toString(QUuid::WithoutBraces);
    o["name"] = macro.name;
    o["steps"] = steps;
    return o;
}

std::optional<Macro> macroFromJson(const QJsonValue &json, QString *problem)
{
    Macro macro{.extra = json.toObject()};
    macro.id = QUuid::fromString(macro.extra.take("id").toString());
    macro.name = macro.extra.take("name").toString().trimmed();
    for (const QJsonValue &stored : macro.extra.take("steps").toArray()) {
        MacroStep step{.extra = stored.toObject()};
        step.command = step.extra.take("command").toString();
        step.argument = argumentFromJson(step.extra.take("argument"));
        macro.steps << step;
        if (step.command.isEmpty() && problem->isEmpty())
            *problem = QStringLiteral("step %1 can't be read").arg(macro.steps.size());
    }
    if (macro.id.isNull())
        *problem = QStringLiteral("it has no id");
    else if (problem->isEmpty())
        *problem = shapeProblem(macro);
    if (!problem->isEmpty())
        return std::nullopt;
    return macro;
}

const SavedListKind<Macro> &savedMacros()
{
    static const SavedListKind<Macro> kind{{QStringLiteral("macro"), QStringLiteral("macros"), macroToJson, macroFromJson},
                                           kMacrosSetting};
    return kind;
}

} // namespace visualis

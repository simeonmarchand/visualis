#include "live/commandsqml.h"

#include "live/commanditems.h"
#include "live/commands.h"
#include "live/livestate.h"
#include "live/macro.h"
#include "output/outputcontroller.h"

#include <QLoggingCategory>
#include <QQmlEngine>

Q_LOGGING_CATEGORY(lcCommands, "visualis.commands")

bool Commands::run(const QString &name, const QVariant &arg)
{
    return runFrom({}, name, arg);
}

bool Commands::runCue(const QString &origin, const QString &name, const QVariant &arg)
{
    return runFrom(origin, name, arg);
}

bool Commands::runFrom(const QString &origin, const QString &name, const QVariant &arg)
{
    QQmlEngine *engine = qmlEngine(this);
    auto *live = engine ? engine->singletonInstance<visualis::LiveState *>("Visualis.Ui", "LiveState") : nullptr;
    if (!live)
        return false;
    if (auto *outputs = engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"))
        outputs->markCommand(name);
    QList<visualis::StepRun> steps;
    const bool ok = visualis::runCommand(*live, name, arg, &steps);
    const QStringList lines = logLines(origin, name, arg, ok, steps);
    if (ok || origin.isEmpty())
        qCInfo(lcCommands).noquote() << lines.first();
    else
        qCWarning(lcCommands).noquote() << lines.first();
    for (const QString &line : lines.mid(1))
        qCInfo(lcCommands).noquote() << line;
    return ok;
}

void Commands::logSlideMacro(const QString &macroId, bool did, const QList<visualis::StepRun> &steps)
{
    for (const QString &line : logLines(QStringLiteral("A slide"), QStringLiteral("run_macro"), macroId, did, steps))
        qCInfo(lcCommands).noquote() << line;
}

QStringList Commands::logLines(const QString &origin, const QString &name, const QVariant &arg, bool did,
                               const QList<visualis::StepRun> &steps) const
{
    QQmlEngine *engine = qmlEngine(this);
    const auto *items = engine ? engine->singletonInstance<CommandItems *>("Visualis.Ui", "CommandItems") : nullptr;
    // The command as the cue log shows it, followed by the stored form for grepping.
    // A stage message's name is its text, which can name a person, so the log file gets only its id (#355).
    const auto described = [items](const QString &command, const QVariant &argument, bool did) {
        const bool named = items && visualis::commandArgument(command) != visualis::CommandArgument::StageMessage;
        QString text = named ? items->text(command, argument) : visualis::commandText(command, argument);
        if (!visualis::commandTitle(command).isEmpty())
            text += QStringLiteral(" (%1)").arg(visualis::commandCode(command, argument));
        return did ? text : text + QStringLiteral(" (nothing to do)");
    };
    QStringList lines{(origin.isEmpty() ? QString() : origin + QStringLiteral(": ")) + described(name, arg, did)};
    for (const auto &[step, stepDid] : steps)
        lines << QStringLiteral("  %1. %2").arg(QString::number(lines.size()), described(step.command, step.argument, stepDid));
    return lines;
}

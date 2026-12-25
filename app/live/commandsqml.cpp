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
    const auto *items = engine->singletonInstance<CommandItems *>("Visualis.Ui", "CommandItems");
    // The command as the cue log shows it, followed by the stored form for grepping.
    // A stage message's name is its text, which can name a person, so the log file gets only its id (#355).
    const auto described = [items](const QString &command, const QVariant &argument) {
        const bool named = items && visualis::commandArgument(command) != visualis::CommandArgument::StageMessage;
        QString text = named ? items->text(command, argument) : visualis::commandText(command, argument);
        if (!visualis::commandTitle(command).isEmpty())
            text += QStringLiteral(" (%1)").arg(visualis::commandCode(command, argument));
        return text;
    };
    QString line = described(name, arg);
    if (!origin.isEmpty())
        line = origin + QStringLiteral(": ") + line;
    if (!ok)
        line += QStringLiteral(" (nothing to do)");
    if (ok || origin.isEmpty())
        qCInfo(lcCommands).noquote() << line;
    else
        qCWarning(lcCommands).noquote() << line;
    for (qsizetype i = 0; i < steps.size(); ++i) {
        const auto &[step, did] = steps[i];
        qCInfo(lcCommands).noquote() << QStringLiteral("  %1. %2%3").arg(QString::number(i + 1), described(step.command, step.argument),
                                                                         did ? QString() : QStringLiteral(" (nothing to do)"));
    }
    return ok;
}

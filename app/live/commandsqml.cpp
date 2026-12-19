#include "live/commandsqml.h"

#include "live/commands.h"
#include "live/livestate.h"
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
    const bool ok = visualis::runCommand(*live, name, arg);
    // The command as the cue log shows it, followed by the stored form for grepping.
    QString line = visualis::commandText(name, arg);
    if (!visualis::commandTitle(name).isEmpty())
        line += QStringLiteral(" (%1)").arg(visualis::commandCode(name, arg));
    if (!origin.isEmpty())
        line = origin + QStringLiteral(": ") + line;
    if (!ok)
        line += QStringLiteral(" (nothing to do)");
    if (ok || origin.isEmpty())
        qCInfo(lcCommands).noquote() << line;
    else
        qCWarning(lcCommands).noquote() << line;
    return ok;
}

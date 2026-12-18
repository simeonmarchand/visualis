#include "live/commandsqml.h"

#include "live/commands.h"
#include "live/livestate.h"
#include "output/outputcontroller.h"

#include <QLoggingCategory>
#include <QQmlEngine>

Q_LOGGING_CATEGORY(lcCommands, "visualis.commands")

namespace {

// An [item, slide] argument prints as "2 5"; arg.toString() would print nothing.
QString argumentText(const QVariant &arg)
{
    return arg.typeId() == QMetaType::QVariantList ? arg.toStringList().join(QLatin1Char(' ')) : arg.toString();
}

} // namespace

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
    QString line = origin.isEmpty() ? name : origin + QStringLiteral(": ") + name;
    if (arg.isValid())
        line += QLatin1Char(' ') + argumentText(arg);
    if (!ok)
        line += QStringLiteral(" (nothing to do)");
    if (ok || origin.isEmpty())
        qCInfo(lcCommands).noquote() << line;
    else
        qCWarning(lcCommands).noquote() << line;
    return ok;
}

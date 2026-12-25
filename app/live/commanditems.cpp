#include "live/commanditems.h"

#include "library/medialibrary.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/macros.h"
#include "live/props.h"
#include "live/stagemessages.h"
#include "live/stagetimers.h"

#include <QQmlEngine>

using namespace visualis;

namespace {

QVariantList rowsOf(const QAbstractItemModel *model, int idRole, int nameRole)
{
    QVariantList rows;
    for (int row = 0; model && row < model->rowCount(); ++row) {
        const QModelIndex index = model->index(row, 0);
        rows << QVariantMap{{"id", model->data(index, idRole)}, {"name", model->data(index, nameRole).toString().simplified()}};
    }
    return rows;
}

// "prop" for a prop; "" for an argument that isn't a saved item.
QString nounOf(CommandArgument kind)
{
    switch (kind) {
    case CommandArgument::Macro: return QStringLiteral("macro");
    case CommandArgument::Prop: return QStringLiteral("prop");
    case CommandArgument::StageMessage: return QStringLiteral("stage message");
    case CommandArgument::StageTimer: return QStringLiteral("stage timer");
    case CommandArgument::StageLayout: return QStringLiteral("stage layout");
    case CommandArgument::Background: return QStringLiteral("background");
    case CommandArgument::None:
    case CommandArgument::SlideIndex:
    case CommandArgument::ItemIndex:
    case CommandArgument::GroupKey:
    case CommandArgument::SongSlide: break;
    }
    return {};
}

} // namespace

CommandItems::CommandItems(const Lists &lists, QObject *parent)
    : QObject(parent)
    , m_lists(lists)
{
    const auto bump = [this] {
        ++m_revision;
        emit changed();
    };
    for (SavedListModel *list : std::initializer_list<SavedListModel *>{lists.macros, lists.props, lists.messages, lists.timers}) {
        if (list)
            connect(list, &SavedListModel::listChanged, this, bump);
    }
    if (lists.templates)
        connect(lists.templates, &TemplateLibrary::entriesChanged, this, bump);
    if (lists.media)
        connect(lists.media, &MediaLibrary::snapshotChanged, this, bump);
}

CommandItems *CommandItems::create(QQmlEngine *qml, QJSEngine *)
{
    const auto get = [qml]<typename T>(QPointer<T> &to, const char *name) {
        to = qml->singletonInstance<T *>("Visualis.Ui", name);
    };
    Lists lists;
    get(lists.macros, "Macros");
    get(lists.props, "Props");
    get(lists.messages, "StageMessages");
    get(lists.timers, "StageTimers");
    get(lists.templates, "TemplateLibrary");
    get(lists.media, "MediaLibrary");
    return new CommandItems(lists);
}

QVariantList CommandItems::items(const QString &kind) const
{
    switch (commandArgumentFromName(kind)) {
    case CommandArgument::Macro: return rowsOf(m_lists.macros, Macros::IdRole, Macros::NameRole);
    case CommandArgument::Prop: return rowsOf(m_lists.props, Props::IdRole, Props::NameRole);
    case CommandArgument::StageMessage: return rowsOf(m_lists.messages, StageMessages::IdRole, StageMessages::TextRole);
    case CommandArgument::StageTimer: return rowsOf(m_lists.timers, StageTimers::IdRole, StageTimers::NameRole);
    case CommandArgument::StageLayout: {
        QVariantList layouts;
        for (const QVariant &entry : m_lists.templates ? m_lists.templates->stageEntries() : QVariantList{})
            layouts << QVariantMap{{"id", entry.toMap()["id"]}, {"name", entry.toMap()["name"]}};
        return layouts;
    }
    default: return {};
    }
}

QVariant CommandItems::first(const QString &kind) const
{
    if (commandArgumentFromName(kind) == CommandArgument::Background)
        return QStringLiteral("#000000");
    const QVariantList all = items(kind);
    return all.isEmpty() ? QVariant() : all.first().toMap()["id"];
}

QString CommandItems::noneSaved(const QString &kind)
{
    const QString noun = nounOf(commandArgumentFromName(kind));
    return noun.isEmpty() ? QString() : tr("Save a %1 first, in the right rail.").arg(noun);
}

QString CommandItems::nameOf(CommandArgument kind, const QString &id) const
{
    if (kind == CommandArgument::Background) {
        const std::optional<BackgroundRef> background = parseBackground(id);
        if (!background || background->isNull())
            return {};
        if (background->mediaAsset().isNull())
            return id;
        return m_lists.media ? m_lists.media->asset(id)["title"].toString() : QString();
    }
    for (const QVariant &item : items(commandArgumentName(kind))) {
        if (QUuid::fromString(item.toMap()["id"].toString()) == QUuid::fromString(id))
            return item.toMap()["name"].toString();
    }
    return {};
}

QString CommandItems::text(const QString &command, const QVariant &argument) const
{
    const CommandArgument kind = commandArgument(command);
    if (nounOf(kind).isEmpty() || !argument.isValid())
        return commandText(command, argument);
    const QString name = nameOf(kind, argument.toString());
    return QStringLiteral("%1 (%2)").arg(commandTitle(command),
                                         name.isEmpty() ? tr("a %1 that's no longer in the library").arg(nounOf(kind)) : name);
}

QString CommandItems::problem(const QString &command, const QVariant &argument) const
{
    return itemProblem(commandArgumentName(commandArgument(command)), argument.toString());
}

QString CommandItems::itemName(const QString &kind, const QString &id) const
{
    return nameOf(commandArgumentFromName(kind), id);
}

QString CommandItems::itemProblem(const QString &kind, const QString &id) const
{
    const CommandArgument argument = commandArgumentFromName(kind);
    if (nounOf(argument).isEmpty())
        return {};
    if (nameOf(argument, id).isEmpty())
        return tr("a %1 that's no longer in the library").arg(nounOf(argument));
    const QUuid asset = argument == CommandArgument::Background ? QUuid::fromString(id) : QUuid();
    return asset.isNull() || !m_lists.media ? QString() : checkMedia(m_lists.media->snapshot(), asset).message;
}

QString CommandItems::macroProblem(const QString &macroId) const
{
    if (!m_lists.macros)
        return {};
    for (const Macro &macro : m_lists.macros->macros()) {
        if (macro.id != QUuid::fromString(macroId))
            continue;
        for (const MacroStep &step : macro.steps) {
            if (!canBeStep(step.command))
                return stepText(step);
            if (const QString why = problem(step.command, step.argument); !why.isEmpty())
                return QStringLiteral("%1: %2").arg(commandTitle(step.command), why);
        }
    }
    return {};
}

#include "live/macros.h"

#include "live/commands.h"
#include "service/servicestore.h"

#include <QQmlEngine>

using namespace visualis;

namespace {

QList<MacroStep> stepsFrom(const QVariantList &list)
{
    QList<MacroStep> steps;
    for (const QVariant &v : list) {
        const QVariantMap step = v.toMap();
        QVariant argument = step["argument"];
        // QML passes a whole number as a double. The library reads it back as an int.
        if (argument.typeId() == QMetaType::Double)
            argument = argumentFromJson(argumentToJson(argument));
        steps << MacroStep{step["command"].toString(), argument, QJsonObject::fromVariantMap(step["extra"].toMap())};
    }
    return steps;
}

// Returns `macro` with this name and these steps.
Macro edited(Macro macro, const QString &name, const QVariantList &steps)
{
    macro.name = name.trimmed();
    macro.steps = stepsFrom(steps);
    return macro;
}

QVariantList stepsToQml(const QList<MacroStep> &steps)
{
    QVariantList list;
    for (const MacroStep &step : steps)
        list << QVariantMap{{"command", step.command}, {"argument", step.argument}, {"extra", step.extra.toVariantMap()},
                            {"known", canBeStep(step.command)},
                            {"title", canBeStep(step.command) ? commandTitle(step.command) : stepText(step)}};
    return list;
}

} // namespace

Macros::Macros(SongLibrary *songs, QObject *parent)
    : SavedListModelOf(songs, savedMacros(), parent)
{
}

Macros *Macros::create(QQmlEngine *qml, QJSEngine *)
{
    return new Macros(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

QVariant Macros::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= items().size())
        return {};
    const Macro &m = items()[index.row()];
    switch (role) {
    case IdRole: return m.id.toString(QUuid::WithoutBraces);
    case NameRole: return m.name;
    case StepsRole: return stepsToQml(m.steps);
    default: return {};
    }
}

QHash<int, QByteArray> Macros::roleNames() const
{
    return {{IdRole, "macroId"}, {NameRole, "name"}, {StepsRole, "steps"}};
}

QString Macros::problem(const QString &name, const QVariantList &steps)
{
    return macroProblem(edited({}, name, steps));
}

bool Macros::usable(const Macro &macro)
{
    const QString why = macroProblem(macro);
    return why.isEmpty() || refuse(tr("The macro can't be saved: %1.").arg(why));
}

bool Macros::add(const QString &name, const QVariantList &steps)
{
    const Macro macro = edited({.id = QUuid::createUuid()}, name, steps);
    return refresh() && usable(macro) && commit(items() + MacroList{macro});
}

bool Macros::edit(const QString &id, const QString &name, const QVariantList &steps)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    MacroList next = items();
    next[row] = edited(next[row], name, steps);
    return usable(next[row]) && commit(next);
}

QVariant Macros::usedBy(const QString &id) const
{
    Library *library = this->library();
    if (!library)
        return {};
    const std::optional<QStringList> titles = ServiceStore(*library).usingMacro(QUuid::fromString(id));
    return titles ? QVariant(*titles) : QVariant();
}

#pragma once

#include "live/macro.h"
#include "live/savedlistmodel.h"

#include <QVariantList>

class QJSEngine;
class QQmlEngine;

// The library's saved macros (#428). LiveState runs them, and livestateqml.h passes it this list.
//
// QML uses the role names macroId, name and steps. Each step is {command, argument, extra, known, title}.
// `known` is false for a step that can't run here, such as one from a newer version. add() and edit() take steps in the
// same form.
class Macros
#ifdef Q_MOC_RUN
    : public SavedListModel   // see SavedListModelOf
#else
    : public SavedListModelOf<visualis::Macro>
#endif
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)
    Q_PROPERTY(int maxSteps READ maxSteps CONSTANT)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, StepsRole };

    explicit Macros(SongLibrary *songs, QObject *parent = nullptr);
    static Macros *create(QQmlEngine *qml, QJSEngine *);

    const visualis::MacroList &macros() const { return items(); }
    static int maxNameLength() { return visualis::kMaxMacroNameLength; }
    static int maxSteps() { return visualis::kMaxMacroSteps; }

    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE bool add(const QString &name, const QVariantList &steps);
    Q_INVOKABLE bool edit(const QString &id, const QString &name, const QVariantList &steps);
    // Returns the titles of the services with a slide that runs the macro (#604), from ServiceStore::usingMacro.
    // Returns undefined when the titles couldn't be read.
    Q_INVOKABLE QVariant usedBy(const QString &id) const;
    // Tells the dialog why a macro with these values can't be saved. Returns "" if it can.
    Q_INVOKABLE static QString problem(const QString &name, const QVariantList &steps);

private:
    // Reports why the macro can't be saved, and returns false.
    bool usable(const visualis::Macro &macro);
};

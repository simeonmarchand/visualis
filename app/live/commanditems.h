#pragma once

#include "live/commands.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class Macros;
class MediaLibrary;
class Props;
class QJSEngine;
class QQmlEngine;
class StageMessages;
class StageTimers;
class TemplateLibrary;

// The saved items that a command's argument can name (#428): macros, props, stage messages, stage timers, stage
// layouts and backgrounds. Settings > Mappings and the macro dialog pick from them here, and the app log, the cue
// log and the rail name them here. In QML a kind is its ArgumentInfo::name, such as "prop".
class CommandItems : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Increases when any of the lists changes, so bindings that call a function here update.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    // The lists the items are in. Any of them can be null.
    struct Lists {
        QPointer<Macros> macros;
        QPointer<Props> props;
        QPointer<StageMessages> messages;
        QPointer<StageTimers> timers;
        QPointer<TemplateLibrary> templates;
        QPointer<MediaLibrary> media;
    };

    explicit CommandItems(const Lists &lists, QObject *parent = nullptr);
    static CommandItems *create(QQmlEngine *qml, QJSEngine *);

    int revision() const { return m_revision; }

    // Whether the kind is picked from one of these lists. A background isn't: BackgroundPicker shows those.
    Q_INVOKABLE static bool isSavedItem(const QString &kind);
    // [{id, name}] in the list's order. Empty for a kind that isn't a saved item.
    Q_INVOKABLE QVariantList items(const QString &kind) const;
    // What a new row or step of this kind starts with: the first item, or defaultArgument for a kind that isn't a
    // saved item. Nothing when none is saved.
    Q_INVOKABLE QVariant first(const QString &kind) const;
    // Why first() has nothing, for the operator, such as "Save a macro first, in the right rail."
    Q_INVOKABLE static QString noneSaved(const QString &kind);
    // The item's name, or "" when it's gone, and why it can't be used, or "".
    Q_INVOKABLE QString itemName(const QString &kind, const QString &id) const;
    Q_INVOKABLE QString itemProblem(const QString &kind, const QString &id) const;
    // The command as the operator reads it, with the item's name: "Show Prop (Giving)".
    Q_INVOKABLE QString text(const QString &command, const QVariant &argument) const;
    // The first step of the macro that can't run, and why; "" when there's none.
    Q_INVOKABLE QString firstBrokenStep(const QString &macroId) const;

signals:
    void changed();

private:
    // What the invokable functions above do, for a kind they've looked up.
    QVariantList items(visualis::CommandArgument kind) const;
    QString nameOf(visualis::CommandArgument kind, const QString &id) const;
    QString problem(visualis::CommandArgument kind, const QString &id) const;

    Lists m_lists;
    int m_revision = 0;
};

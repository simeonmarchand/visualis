#pragma once

#include "live/savedlistmodel.h"
#include "live/slidelabel.h"

#include <functional>

class QJSEngine;
class QQmlEngine;

// The library's slide labels (#405), which the Labels pane in Settings edits. The slide menus and the
// slide inspector list them. Each labelled slide gets its label's name and color from here.
class SlideLabels
#ifdef Q_MOC_RUN
    : public SavedListModel   // see SavedListModelOf
#else
    : public SavedListModelOf<visualis::SlideLabel>
#endif
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Increases on every change to the list, so bindings that call shown() update.
    Q_PROPERTY(int revision READ revision NOTIFY listChanged)
    // The labels as {id, name, color}, for the slide menus to list.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY listChanged)
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, ColorRole };

    explicit SlideLabels(SongLibrary *songs, QObject *parent = nullptr);
    static SlideLabels *create(QQmlEngine *qml, QJSEngine *);

    const QList<visualis::SlideLabel> &labels() const { return items(); }
    int revision() const { return m_revision; }
    QVariantList entries() const;
    static int maxNameLength();

    // The roles are labelId, name and color. `color` is "" for a label without a color.
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Returns the {name, color} that a slide shows for `label`, which is {id, name} as the slide stores
    // it. They come from the list's entry with that id. If the list has no such entry, the result is the
    // stored name without a color. The result is {} for a slide without a label.
    Q_INVOKABLE QVariantMap shown(const QVariantMap &label) const;

    // Adds a label at the end with an unused name. Returns false when the label couldn't be saved.
    Q_INVOKABLE bool add();
    // Refuses a name that another label has, because the operator couldn't tell them apart in the menus.
    Q_INVOKABLE bool setName(const QString &id, const QString &name);
    // "" means no color.
    Q_INVOKABLE bool setColor(const QString &id, const QString &color);

private:
    bool hasName(const QString &name, qsizetype exceptRow = -1) const;
    bool change(qsizetype row, const std::function<void(visualis::SlideLabel &)> &edit);

    int m_revision = 0;
};

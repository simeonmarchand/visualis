#pragma once

#include "library/listdiff.h"
#include "library/songlibrary.h"
#include "live/savedliststore.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <algorithm>
#include <functional>

// One of the library's saved lists (savedlist.h), which the right rail, Settings or the media pane
// shows and edits. The list is the stage messages (#373), the stage timers (#372), the props
// (#376), the macros (#428), the slide labels (#405) or the media playlists (#419). It reloads when another library opens. QML sees only this
// class. SavedListModelOf holds the items.
//
// Each edit names its item by id. It saves immediately and doesn't wait on another program's lock.
// An edit that can't be made or saved changes nothing, returns false, and puts the reason in
// `report`. Every edit fails this way while the saved list can't be read.
class SavedListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("SavedListModel is an interface: use StageMessages, StageTimers, Props, Macros, SlideLabels or MediaPlaylists")
    Q_PROPERTY(int count READ rowCount NOTIFY listChanged)
    // Increases on every change to the list, so bindings that call a function of the list update.
    Q_PROPERTY(int revision READ revision NOTIFY listChanged)
    // Why the last edit failed, or why the saved list couldn't be read. The rail or Settings shows it.
    // It's empty after a successful edit.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // Why the saved list couldn't be read, or "". The list then has no items.
    Q_PROPERTY(QString readError READ readError NOTIFY listChanged)

public:
    virtual QString readError() const = 0;
    int revision() const { return m_revision; }
    QString report() const { return m_report.isEmpty() ? readError() : m_report; }

    // The item's roles by name, or nothing when the item is no longer in the list.
    Q_INVOKABLE QVariantMap fields(const QString &id) const;
    // Moves the item up (-1) or down (1). Does nothing at either end.
    Q_INVOKABLE virtual bool move(const QString &id, int by) = 0;
    Q_INVOKABLE virtual bool remove(const QString &id) = 0;
    Q_INVOKABLE void clearReport() { setReport({}); }

signals:
    void listChanged();
    void reportChanged();

protected:
    explicit SavedListModel(SongLibrary *songs, QObject *parent);

    // Shows the open library's list, or why it can't be read.
    virtual void sync() = 0;
    // The row of the item with this id, or -1.
    virtual qsizetype rowOf(const QString &id) const = 0;

    visualis::Library *library() const { return m_songs ? m_songs->library() : nullptr; }
    void setReport(const QString &why);
    // Reports why an edit can't be made, and returns false.
    bool refuse(const QString &why);
    static void logProblem(const QString &problem);

private:
    QPointer<SongLibrary> m_songs;
    QString m_report;
    int m_revision = 0;
};

// Holds the items. A subclass adds its roles and its own add() and edit(). Both start with
// refresh() or find() and end with commit().
// QML's type information can't follow a template base class, and would lose `count`, `report` and the
// edits. So a subclass names SavedListModel as its base when moc reads it. SavedListModel is the
// nearest base with a Q_OBJECT, so the code moc generates is correct.
template <typename T>
class SavedListModelOf : public SavedListModel
{
public:
    // One row per item, in list order.
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(items().size()); }
    QString readError() const override { return m_saved.error; }
    bool move(const QString &id, int by) override;
    bool remove(const QString &id) override;

protected:
    SavedListModelOf(SongLibrary *songs, const visualis::SavedListKind<T> &kind, QObject *parent)
        : SavedListModel(songs, parent)
        , m_kind(kind)
    {
        SavedListModelOf::sync();
    }

    const QList<T> &items() const { return m_saved.items; }
    qsizetype rowOf(const QString &id) const override;
    // Before an edit, picks up items that an import or another program added. When the read fails,
    // refuses the edit, returns false and keeps the list as shown.
    bool refresh();
    // The row of the item with this id, after a refresh(). If there is none, refuses the edit and
    // returns -1.
    qsizetype find(const QString &id);
    // Saves `next` and shows it.
    bool commit(const QList<T> &next);
    // Saves an edit to the item at `row`.
    bool change(qsizetype row, const std::function<void(T &)> &edit);
    // Returns whether any item except the one at `exceptRow` has this name, ignoring case. Used for lists
    // whose items have a `name` shown in menus, where the operator couldn't tell two equal names apart.
    bool hasName(const QString &name, qsizetype exceptRow = -1) const;

private:
    void sync() override;
    // Shows `saved` and replaces only the rows that changed, so a field keeps its focus during typing.
    void show(const visualis::SavedList<T> &saved);

    const visualis::SavedListKind<T> &m_kind;
    visualis::SavedList<T> m_saved;   // as the library has it
};

template <typename T>
void SavedListModelOf<T>::sync()
{
    const visualis::Library *lib = library();
    const visualis::SavedList<T> saved = lib ? loadSavedList(*lib, m_kind) : visualis::SavedList<T>{};
    if (saved == m_saved)
        return;
    if (!saved.error.isEmpty())
        logProblem(saved.error);
    for (const QString &w : saved.warnings)
        logProblem(w);
    show(saved);
}

template <typename T>
bool SavedListModelOf<T>::refresh()
{
    const visualis::Library *lib = library();
    if (!lib)
        return refuse(SavedListModel::tr("The library isn't open, so %1 can't be changed.").arg(m_kind.many));
    const visualis::SavedList<T> saved = loadSavedList(*lib, m_kind);
    if (!saved.error.isEmpty()) {
        logProblem(saved.error);
        return refuse(saved.error);
    }
    if (saved != m_saved)
        show(saved);
    return true;
}

template <typename T>
void SavedListModelOf<T>::show(const visualis::SavedList<T> &saved)
{
    const QString before = report();
    const QList<T> was = m_saved.items;
    const QList<T> &now = saved.items;
    const auto [first, last] = keptEnds(was, now, [](const T &a, const T &b) { return a.id == b.id; });
    if (const qsizetype gone = was.size() - first - last; gone > 0) {
        beginRemoveRows({}, int(first), int(first + gone - 1));
        m_saved.items.remove(first, gone);
        endRemoveRows();
    }
    const qsizetype added = now.size() - first - last;
    if (added > 0)
        beginInsertRows({}, int(first), int(first + added - 1));
    m_saved = saved;
    if (added > 0)
        endInsertRows();
    const auto showRow = [&](qsizetype old, qsizetype row) {
        if (was[old] != now[row])
            emit dataChanged(index(int(row)), index(int(row)));
    };
    for (qsizetype i = 0; i < first; ++i)
        showRow(i, i);
    for (qsizetype i = last; i > 0; --i)
        showRow(was.size() - i, now.size() - i);
    emit listChanged();
    if (report() != before)
        emit reportChanged();
}

template <typename T>
qsizetype SavedListModelOf<T>::rowOf(const QString &id) const
{
    const QUuid wanted = QUuid::fromString(id);
    const auto found = std::find_if(items().cbegin(), items().cend(), [&wanted](const T &item) { return item.id == wanted; });
    return found == items().cend() ? -1 : found - items().cbegin();
}

template <typename T>
qsizetype SavedListModelOf<T>::find(const QString &id)
{
    if (!refresh())
        return -1;
    const qsizetype row = rowOf(id);
    if (row < 0)
        refuse(SavedListModel::tr("That %1 is no longer in the list.").arg(m_kind.one));
    return row;
}

template <typename T>
bool SavedListModelOf<T>::commit(const QList<T> &next)
{
    // Every edit starts with refresh() or find(), so the library is open.
    if (const visualis::Library::WriteNow w = saveSavedList(*library(), m_kind, m_saved, next); !w.ok()) {
        return refuse(w.busy() ? SavedListModel::tr("Couldn't save the %1: the library is in use by another program. "
                                                    "Try again.").arg(m_kind.many)
                               : SavedListModel::tr("Couldn't save the %1: %2").arg(m_kind.many, w.error));
    }
    setReport({});
    visualis::SavedList<T> saved = m_saved;
    saved.items = next;
    show(saved);
    return true;
}

template <typename T>
bool SavedListModelOf<T>::change(qsizetype row, const std::function<void(T &)> &edit)
{
    QList<T> next = items();
    edit(next[row]);
    return commit(next);
}

template <typename T>
bool SavedListModelOf<T>::hasName(const QString &name, qsizetype exceptRow) const
{
    for (qsizetype i = 0; i < items().size(); ++i) {
        if (i != exceptRow && items()[i].name.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

template <typename T>
bool SavedListModelOf<T>::move(const QString &id, int by)
{
    const qsizetype from = find(id);
    if (from < 0)
        return false;
    const qsizetype to = from + (by < 0 ? -1 : 1);
    if (by == 0 || to < 0 || to >= items().size())
        return true;
    QList<T> next = items();
    next.move(from, to);
    return commit(next);
}

template <typename T>
bool SavedListModelOf<T>::remove(const QString &id)
{
    const qsizetype row = find(id);
    if (row < 0)
        return false;
    QList<T> next = items();
    next.removeAt(row);
    return commit(next);
}

#pragma once

#include "song/grouplist.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class Library;
}

// The church-wide group list (#429), as Settings → Groups edits it: the color new groups of
// each name get, and the letter Shift plus it jumps to. Kept in the open library's settings;
// a library that has none uses builtInGroups(). SongLibrary owns it and it follows
// SongLibrary's library.
class GroupLibrary : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Goes up on every change to the list, for bindings that call hotKeyFor.
    Q_PROPERTY(int revision READ revision NOTIFY groupsChanged)
    // Why the last edit wasn't made, for Settings; empty after one that was.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    enum Role { NameRole = Qt::UserRole + 1, ColorRole, HotKeyRole };

    explicit GroupLibrary(SongLibrary *songs);
    // The one SongLibrary owns, so QML and C++ share it.
    static GroupLibrary *create(QQmlEngine *qml, QJSEngine *);

    const visualis::GroupList &groups() const { return m_groups.list(); }
    const visualis::GroupMatcher &matcher() const { return m_groups; }
    int revision() const { return m_revision; }
    QString report() const { return m_report; }

    // One row per group, in list order: name, color, hotKey.
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The letter a group with this label jumps to (GroupMatcher::hotKey), for the slide tiles.
    Q_INVOKABLE QString hotKeyFor(const QString &label) const;

    // Each edit is saved at once without waiting on another program's lock. One that can't be
    // made or saved leaves the list as it was, returns false, and says why in `report`.
    // A name a song's label couldn't tell from another entry's is refused: that entry would
    // never be used.
    Q_INVOKABLE bool setName(int index, const QString &name);
    // "" for no color.
    Q_INVOKABLE bool setColor(int index, const QString &color);
    // One letter, or "" for no key.
    Q_INVOKABLE bool setHotKey(int index, const QString &key);
    // Adds a group at the end with a name not yet used, and returns its index; -1 if not saved.
    Q_INVOKABLE int add();
    Q_INVOKABLE bool remove(int index);

signals:
    void groupsChanged();
    void reportChanged();

private:
    void reload();
    bool refuse(const QString &why);
    // Saves `next` to the library; on success clears the report. The caller then shows it with
    // setGroups, inside the model's begin/end calls.
    bool write(const visualis::GroupList &next);
    void setGroups(visualis::GroupList next);
    // Saves entry `index` changed by `change`, and updates its row.
    bool editEntry(int index, const std::function<void(visualis::GroupPreset &)> &change);
    visualis::Library *library() const;

    QPointer<SongLibrary> m_songs;
    visualis::GroupMatcher m_groups;
    int m_revision = 0;
    QString m_report;
};

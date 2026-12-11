#pragma once

#include "song/grouplist.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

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
class GroupLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // {name, color, hotKey} per group, in list order.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY groupsChanged)
    // Why the last edit wasn't made, for Settings; empty after one that was.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    explicit GroupLibrary(SongLibrary *songs);
    // The one SongLibrary owns, so QML and C++ share it.
    static GroupLibrary *create(QQmlEngine *qml, QJSEngine *);

    const visualis::GroupList &groups() const { return m_groups; }
    QVariantList entries() const;
    QString report() const { return m_report; }

    // The letter a group with this label jumps to (see groupHotKey), for the slide tiles.
    Q_INVOKABLE QString hotKeyFor(const QString &label) const;

    // Each edit is saved at once without waiting on another program's lock. One that can't be
    // made or saved leaves the list as it was, returns false, and says why in `report`.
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
    bool save(const visualis::GroupList &next);
    bool nameTaken(const QString &name, int except) const;
    visualis::Library *library() const;

    QPointer<SongLibrary> m_songs;
    visualis::GroupList m_groups;
    QString m_report;
};

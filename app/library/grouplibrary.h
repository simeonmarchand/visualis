#pragma once

#include "library/guardedsetting.h"
#include "song/grouplist.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class Library;
}

// The church-wide group list (#429), which the Groups pane in Settings edits. Each entry
// gives the color that new groups with its name get and the letter that jumps to them with
// Shift. The list is stored in the open library's settings, and a library without one uses
// builtInGroups(). SongLibrary owns the list, and the list tracks the library SongLibrary has
// open.
class GroupLibrary : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Increases on every change to the list, so bindings that call hotKeyFor update.
    Q_PROPERTY(int revision READ revision NOTIFY groupsChanged)
    // The groups' names in list order, for Edit mode's Add Group menu.
    Q_PROPERTY(QStringList names READ names NOTIFY groupsChanged)
    // Why the library's list couldn't be read (#610), or "" when it was read. Until it can be read, the
    // built-in list is used. Every edit is refused, so that none overwrites the stored list.
    Q_PROPERTY(QString readProblem READ readProblem NOTIFY groupsChanged)
    // Whether the problem is damage. A backup can bring the list back, or startOver replaces it.
    Q_PROPERTY(bool damaged READ damaged NOTIFY groupsChanged)
    // Why the last edit failed, for Settings to show. Empty after a successful edit.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    enum Role { NameRole = Qt::UserRole + 1, ColorRole, HotKeyRole };

    explicit GroupLibrary(SongLibrary *songs);
    // The instance SongLibrary owns, so QML and C++ share one list.
    static GroupLibrary *create(QQmlEngine *qml, QJSEngine *);
    // Reads the list from the open library. If another program has locked the library, it retries until it
    // can read the list.
    void reload();

    const visualis::GroupList &groups() const { return m_groups.list(); }
    const visualis::GroupMatcher &matcher() const { return m_groups; }
    int revision() const { return m_revision; }
    QStringList names() const;
    QString readProblem() const { return m_setting.problem(); }
    bool damaged() const { return m_setting.damaged(); }
    QString report() const { return m_report; }

    // One row per group, in list order, with the roles name, color, and hotKey.
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The letter that jumps to a group with this label, from GroupMatcher::hotKey. The slide
    // tiles show it.
    Q_INVOKABLE QString hotKeyFor(const QString &label) const;

    // Each edit is saved immediately, without waiting on another program's lock. An edit that
    // can't be made or saved leaves the list unchanged, returns false, and puts the reason in
    // `report`.
    // The list refuses a name that a song's label couldn't tell apart from another entry's
    // name, because that entry would never be used.
    Q_INVOKABLE bool setName(int index, const QString &name);
    // "" for no color.
    Q_INVOKABLE bool setColor(int index, const QString &color);
    // One letter, or "" for no key.
    Q_INVOKABLE bool setHotKey(int index, const QString &key);
    // Adds a group at the end with an unused name and returns its index, or -1 if saving failed.
    Q_INVOKABLE int add();
    Q_INVOKABLE bool remove(int index);
    // Replaces a damaged list with the built-in one (#612). The library keeps the damaged text under another
    // key. If the stored text isn't the damaged text that was shown, it changes nothing and reads the list
    // again. Returns false, with the reason in `report`, if it replaced nothing.
    Q_INVOKABLE bool startOver();

signals:
    void groupsChanged();
    void reportChanged();

private:
    // Reads the list and shows it, unless the read fails for the same reason as before.
    void read();
    void setReport(const QString &why);
    bool refuse(const QString &why);
    // Saves `next` to the library and clears the report on success. The caller then shows the
    // list with setGroups, between the model's begin and end calls. If the stored list couldn't be read, it
    // reads it again and refuses to save, because `next` was made from the built-in list.
    bool write(const visualis::GroupList &next);
    void setGroups(visualis::GroupList next);
    // Saves entry `index` as modified by `change` and updates its row.
    bool editEntry(int index, const std::function<void(visualis::GroupPreset &)> &change);
    visualis::Library *library() const;

    QPointer<SongLibrary> m_songs;
    visualis::GroupMatcher m_groups;
    int m_revision = 0;
    GuardedSetting m_setting;
    QJsonArray m_skipped;   // the stored entries that can't be used, written back with every edit
    QString m_report;
};

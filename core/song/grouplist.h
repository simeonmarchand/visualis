#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace visualis {

// One entry of the church-wide group list (#429), as ProPresenter's Settings → Groups: the
// color new groups of this name get, and the letter that Shift plus it jumps to.
struct GroupPreset {
    QString name;
    QString color;      // "#rrggbb", or empty for none
    QString hotKey;     // one letter A-Z, or empty for no key

    bool operator==(const GroupPreset &) const = default;
};

using GroupList = QList<GroupPreset>;

// The list a library starts with: each known section kind, colored as before #429, with its
// first letter as its hot key.
GroupList builtInGroups();

// The entry a song's group label belongs to, ignoring case, spelling, and language ("Spanish -
// Pre Chorus 2" -> "Pre-Chorus"): one with the same number first, else the one with none, so
// "Verse" covers every verse. Null when no entry matches.
const GroupPreset *findGroup(const GroupList &list, const QString &label);

// The color a new group with this label gets: its entry's, or empty.
QString groupColor(const GroupList &list, const QString &label);

// The letter that jumps to a group with this label: its entry's (empty when the entry has
// none), or for a label with no entry, its first letter, as before #429.
QString groupHotKey(const GroupList &list, const QString &label);

// "A".."Z" for a letter in either case, otherwise empty.
QString normalizedHotKey(const QString &key);

// As stored in the library's settings: [{"name", "color", "hotKey"}, ...].
QString groupListToJson(const GroupList &list);
// Fails soft: text that isn't a JSON array gives the built-in list, an entry with no name is
// skipped, and a bad color or key is dropped, each with a warning.
GroupList groupListFromJson(const QString &json, QStringList *warnings = nullptr);

} // namespace visualis

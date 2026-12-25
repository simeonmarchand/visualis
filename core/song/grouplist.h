#pragma once

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace visualis {

// One entry of the church-wide group list (#429), modeled on ProPresenter's Groups settings.
// It holds the color that new groups with this name get and the letter that jumps to them
// with Shift.
struct GroupPreset {
    QString name;
    QString color;      // "#rrggbb", or empty for none
    QString hotKey;     // one letter A-Z, or empty for no key

    bool operator==(const GroupPreset &) const = default;
};

using GroupList = QList<GroupPreset>;

// The list a library starts with. It has each known section kind in the color it had before
// #429, with its first letter as its hot key.
GroupList builtInGroups();

// The color that a new group with this label got before #429, from the built-in list. The
// #266 remap recolors songs saved with it.
QString defaultGroupColor(const QString &label);

// Finds the entry of a group list that a song's group label belongs to. It parses each
// entry's name once, so keep one GroupMatcher per list. Parsing a label takes long enough to
// delay a key press.
class GroupMatcher
{
public:
    explicit GroupMatcher(GroupList list = builtInGroups());

    const GroupList &list() const { return m_list; }

    // The entry a label belongs to, ignoring case, spelling, and language. For example,
    // "Spanish - Pre Chorus 2" belongs to "Pre-Chorus". An entry with the same number wins,
    // then the entry with no number, so "Verse" covers every verse. Null when no entry matches.
    const GroupPreset *find(const QString &label) const;
    // The color that a new group with this label gets. It is the entry's color, or empty.
    QString color(const QString &label) const;
    // The letter that jumps to a group with this label. It is the entry's key in every
    // language, so "Spanish - Chorus" gets Chorus's key, or nothing when that entry has no key.
    // A label with no entry gets its first letter as written, as before #429.
    QString hotKey(const QString &label) const;
    // The index of the entry, other than `except`, that an entry named `name` couldn't be told
    // apart from. Two entries can't be told apart when they have the same kind and number, in
    // any language. Returns -1 when there is no such entry.
    qsizetype sameAs(const QString &name, qsizetype except = -1) const;

private:
    struct Parsed {
        QString kind;
        std::optional<int> number;
    };
    GroupList m_list;
    QList<Parsed> m_parsed;   // per entry of m_list
};

// "A" through "Z" for a letter in either case, otherwise empty.
QString normalizedHotKey(const QString &key);

// The format in the library's settings is [{"name", "color", "hotKey"}, ...]. `skipped` comes from
// SavedGroups.
QString groupListToJson(const GroupList &list, const QJsonArray &skipped = {});

// The group list as the library stores it. A default-constructed one describes a library that has never
// saved one.
struct SavedGroups {
    GroupList groups = builtInGroups();
    // Entries with no name. groupListToJson writes them back, so an edit never loses them.
    QJsonArray skipped;
    QStringList warnings;   // what was skipped, and each bad color or key that was dropped
    // Why none of the stored text can be used. `groups` then holds the built-in list. Saving it would
    // overwrite the stored text.
    QString error;
};
// A list saved without entries stays empty.
SavedGroups groupListFromJson(const QString &json);

} // namespace visualis

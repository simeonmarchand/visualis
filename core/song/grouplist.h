#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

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

// The color a new group with this label got before #429, from the built-in list. Songs saved
// with it are recolored by the #266 remap.
QString defaultGroupColor(const QString &label);

// Finds the entry of a group list that a song's group label belongs to. It parses each entry's
// name once, so keep one per list: parsing a label is slow enough to matter on a key press.
class GroupMatcher
{
public:
    explicit GroupMatcher(GroupList list = builtInGroups());

    const GroupList &list() const { return m_list; }

    // The entry a label belongs to, ignoring case, spelling, and language ("Spanish - Pre Chorus
    // 2" -> "Pre-Chorus"): one with the same number first, else the one with none, so "Verse"
    // covers every verse. Null when no entry matches.
    const GroupPreset *find(const QString &label) const;
    // The color a new group with this label gets: its entry's, or empty.
    QString color(const QString &label) const;
    // The letter that jumps to a group with this label: its entry's, whatever the language, so
    // "Spanish - Chorus" gets Chorus's key (empty when the entry has none). A label with no entry
    // gets its first letter as written, as before #429.
    QString hotKey(const QString &label) const;
    // The index of the entry, other than `except`, that an entry named `name` couldn't be told
    // apart from: the same kind and number, in any language. -1 when there's none.
    qsizetype sameAs(const QString &name, qsizetype except = -1) const;

private:
    struct Parsed {
        QString kind;
        std::optional<int> number;
    };
    GroupList m_list;
    QList<Parsed> m_parsed;   // per entry of m_list
};

// "A".."Z" for a letter in either case, otherwise empty.
QString normalizedHotKey(const QString &key);

// As stored in the library's settings: [{"name", "color", "hotKey"}, ...].
QString groupListToJson(const GroupList &list);
// Fails soft: text that isn't a JSON array gives the built-in list, an entry with no name is
// skipped, and a bad color or key is dropped, each with a warning.
GroupList groupListFromJson(const QString &json, QStringList *warnings = nullptr);

} // namespace visualis

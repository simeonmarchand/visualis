#pragma once

#include "library/library.h"
#include "live/savedlist.h"

#include <algorithm>

namespace visualis {

// Loads and saves the lists of a SavedListKind (savedlist.h). Each list is one library setting. The
// app's list, the export and the import all read and write it here, so they treat a damaged list
// alike.

// Returns the kind's built-ins when the library has never saved the list, and an error when the read
// failed. A list saved without items stays empty.
template <typename T>
SavedList<T> savedListFrom(const SavedListKind<T> &kind, const Library::SettingRead &stored)
{
    if (!stored.error.isEmpty())
        return {{}, {}, {}, QStringLiteral("The saved %1 couldn't be read: %2").arg(kind.many, stored.error)};
    if (!stored.value.isEmpty())
        return savedListFromJson(kind, stored.value);
    return {kind.builtIns ? kind.builtIns() : QList<T>{}, {}, {}, {}};
}

template <typename T>
SavedList<T> loadSavedList(const Library &library, const SavedListKind<T> &kind)
{
    return savedListFrom(kind, library.readSetting(kind.setting));
}

// Replaces the items in `loaded` with `items` and saves them, along with the entries that couldn't
// be read. Doesn't wait on another program's lock. Returns an error when `loaded` couldn't be read
// at all, so a damaged list is never overwritten.
template <typename T>
Library::WriteNow saveSavedList(Library &library, const SavedListKind<T> &kind, const SavedList<T> &loaded,
                                const QList<T> &items)
{
    if (!loaded.error.isEmpty())
        return {Library::WriteNow::Outcome::Failed,
                QStringLiteral("the saved list couldn't be read, so it was left as it is")};
    return library.setSetting(kind.setting, savedListToJson(kind, items, loaded.skipped));
}

struct AddedToSavedList {
    int added = 0;
    int alreadyThere = 0;   // the library has their ids, and its own are left as they are
    QString error;          // nothing was added
};
// Adds the items that the library lacks after the library's own. If the library has never saved the
// list, an item replaces the built-in with the same id when the two differ, because the operator hasn't
// chosen that built-in. Otherwise a move to a new Mac would lose the operator's changes to the
// built-ins. An item that is the same as the built-in isn't counted.
template <typename T>
AddedToSavedList addToSavedList(Library &library, const SavedListKind<T> &kind, const QList<T> &items)
{
    const Library::SettingRead stored = library.readSetting(kind.setting);
    const SavedList<T> own = savedListFrom(kind, stored);
    const bool neverSaved = stored.value.isEmpty();   // or unread, and then saveSavedList refuses
    AddedToSavedList result;
    QList<T> all = own.items;
    int added = 0;
    for (const T &item : items) {
        const auto same = std::find_if(all.begin(), all.end(), [&item](const T &o) { return o.id == item.id; });
        if (same == all.end()) {
            all << item;
            ++added;
        } else if (!neverSaved) {
            ++result.alreadyThere;
        } else if (*same != item) {
            *same = item;
            ++added;
        }
    }
    if (added == 0)
        return result;
    if (const Library::WriteNow w = saveSavedList(library, kind, own, all); !w.ok())
        result.error = w.busy() ? QStringLiteral("the library is in use by another program") : w.error;
    else
        result.added = added;
    return result;
}

} // namespace visualis

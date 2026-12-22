#pragma once

#include "library/library.h"
#include "live/savedlist.h"

#include <algorithm>

namespace visualis {

// Loads and saves the lists of a SavedListKind (savedlist.h). Each list is one library setting. The
// app's list, the export and the import all read and write it here, so they treat a damaged list
// alike.

// Returns an empty list when nothing is saved, and an error when the read fails.
template <typename T>
SavedList<T> loadSavedList(const Library &library, const SavedListKind<T> &kind)
{
    const Library::SettingRead stored = library.readSetting(kind.setting);
    if (!stored.error.isEmpty())
        return {{}, {}, {}, QStringLiteral("The saved %1 couldn't be read: %2").arg(kind.many, stored.error)};
    return stored.value.isEmpty() ? SavedList<T>{} : savedListFromJson(kind, stored.value);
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
// Adds the items the library lacks after its own.
template <typename T>
AddedToSavedList addToSavedList(Library &library, const SavedListKind<T> &kind, const QList<T> &items)
{
    const SavedList<T> own = loadSavedList(library, kind);
    AddedToSavedList result;
    QList<T> all = own.items;
    for (const T &item : items) {
        if (std::any_of(own.items.cbegin(), own.items.cend(), [&item](const T &o) { return o.id == item.id; }))
            ++result.alreadyThere;
        else
            all << item;
    }
    if (all.size() == own.items.size())
        return result;
    if (const Library::WriteNow w = saveSavedList(library, kind, own, all); !w.ok())
        result.error = w.busy() ? QStringLiteral("the library is in use by another program") : w.error;
    else
        result.added = int(all.size() - own.items.size());
    return result;
}

} // namespace visualis

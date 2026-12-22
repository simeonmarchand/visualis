#pragma once

#include "library/library.h"
#include "live/songusage.h"

namespace visualis {

// The library's song usage entries (GLOSSARY.md "Song usage entry", #378). It keeps one per song,
// service and local day, whatever happens to the song or the service later.

struct SongUsageWrite {
    QString error;       // for the operator; empty when it was saved
    bool busy = false;   // NowOrBusy: another program holds the write lock; try again
    bool ok() const { return error.isEmpty(); }
};

// Adds the entries the library doesn't have yet, all or none.
SongUsageWrite addSongUsage(Library &library, const QList<SongUsage> &used,
                            Library::Transaction::Lock lock = Library::Transaction::Lock::NowOrBusy);
SongUsageWrite removeSongUsage(Library &library, const QUuid &id);

struct SongUsageEntry {
    // As recorded, except that a song recorded without a CCLI number has the number that the library's
    // song has now. The operator can then look a number up once, in the song.
    SongUsage usage;
    QString serviceTitle;   // the service's title now; empty for none or a deleted one
};
struct SongUsageList {
    QList<SongUsageEntry> entries;   // oldest first
    QString error;                   // the driver's text when the read failed
};
SongUsageList songUsage(const Library &library, const QDate &from, const QDate &to);

// Whether the song has an entry in the same service that came up at `since` or later, on any day.
bool songUsedSince(const Library &library, const ShownSong &song, const QDateTime &since);

} // namespace visualis

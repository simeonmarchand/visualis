#pragma once

#include "library/library.h"
#include "live/songusage.h"

namespace visualis {

// The library's song usage entries (GLOSSARY.md "Song usage entry", #378). The library keeps one per
// song, service and usage day, even if the song or the service is later changed or deleted.

// Adds the entries the library doesn't have yet, and updates the last time of those it has. It saves
// all of them or none.
Library::WriteNow addSongUsage(Library &library, const QList<SongUsage> &used,
                               Library::Transaction::Lock lock = Library::Transaction::Lock::NowOrBusy);
Library::WriteNow removeSongUsage(Library &library, const QUuid &id);

struct SongUsageEntry {
    // The entries as recorded, with one exception. A song recorded without a CCLI number gets the
    // number that the library's song has now, so the operator only has to add it once, in the song.
    SongUsage usage;
    QString serviceTitle;   // the service's title now; empty for none or a deleted one
    // UTC. When the song last came up that day and stayed up long enough to count, which is shownAt
    // if it came up once. A song rehearsed and then sung has both times.
    QDateTime lastShownAt;
};
struct SongUsageList {
    QList<SongUsageEntry> entries;   // oldest first
    QString error;                   // the driver's text when the read failed
};
SongUsageList songUsage(const Library &library, const QDate &from, const QDate &to);

} // namespace visualis

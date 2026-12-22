#pragma once

#include "library/library.h"
#include "live/songusage.h"

namespace visualis {

// The library's song usage entries (GLOSSARY.md "Song usage entry", #378). It keeps one per song,
// service and usage day, whatever happens to the song or the service later.

// Adds the entries the library doesn't have yet, all or none.
Library::WriteNow addSongUsage(Library &library, const QList<SongUsage> &used,
                               Library::Transaction::Lock lock = Library::Transaction::Lock::NowOrBusy);
Library::WriteNow removeSongUsage(Library &library, const QUuid &id);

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

} // namespace visualis

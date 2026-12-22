#pragma once

#include "live/liveitem.h"
#include "live/savedlist.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

class LiveState;

// Whether both are the same song from the same service, even if the song's details differ.
inline bool sameSong(const LayerSong &a, const LayerSong &b) { return a.id == b.id && a.service == b.service; }

// The songs whose lyrics the audience output draws, each listed once. Assumes the output is on.
// Returns none while black or the logo covers the output.
QList<LayerSong> readableSongs(const LiveState &live);

// The usage day for a song shown at `local`, a local time. A usage day runs from 4:00 in the morning
// to 4:00 the next morning, so a service that goes past midnight is all on one day.
QDate usageDay(const QDateTime &local);

// A song the audience can read, and the folder of the library it came from.
struct ShownSong {
    QString library;
    LayerSong song;

    bool sameAs(const ShownSong &other) const { return sameSong(song, other.song) && library == other.library; }
};

// One use of a song (GLOSSARY.md "Song usage entry", #378).
struct SongUsage {
    QUuid id;
    QDateTime shownAt;       // UTC; when it first came up
    // UTC; when it last came up for a showing that counted, or shownAt if it came up once. A song
    // that was rehearsed and then sung has both times.
    QDateTime lastShownAt;
    QDate day;           // the usage day then, where the computer was
    QString library;     // as in ShownSong
    LayerSong song;
};

// The entries as a library export lists them, for savedlist.h. Leaves out `library`. The library keeps
// them in a table (songusagestore.h), so the kind has no `setting`.
const SavedListKind<SongUsage> &exportedSongUsage();

// Decides when a shown song counts as used. The audience must have been able to read it for
// kMinimumMs in total, in one service on one usage day, so an accidental click doesn't count. A song
// that is still up when the next usage day starts belongs to the day it came up. Showings too short to
// count add up within the day, so a few seconds from a rehearsal count towards the service's.
//
// It reports a song again when the song leaves and comes back for another kMinimumMs. The library
// keeps one entry per song, service and usage day (songusagestore.h), so the second report only
// updates its last time, unless the operator removed the entry, for example after a rehearsal.
class SongUsageCounter
{
public:
    static constexpr int kMinimumMs = 10'000;
    explicit SongUsageCounter(int minimumMs = kMinimumMs) : m_minimumMs(minimumMs) {}

    // `shown` is what the audience can read from `now` on, and `now` is local time. `awakeMs` is a
    // clock that stops while the computer sleeps and that nobody sets (awakeclock.h). Time on screen
    // is measured by it, so sleep or a corrected clock doesn't count. Returns the songs that reached
    // the minimum since the last call.
    QList<SongUsage> update(const QList<ShownSong> &shown, const QDateTime &now, qint64 awakeMs);
    // The time from the last update() until the next song reaches the minimum, if nothing changes.
    std::optional<int> msToNext() const;

private:
    struct Showing {
        ShownSong song;
        QDateTime began;    // UTC; when it first came up
        QDateTime cameUp;   // UTC; when it last came up
        QDate day;          // the usage day it began
        qint64 ms = 0;
        bool up = true;
        bool counted = false;
    };

    int m_minimumMs;
    std::optional<qint64> m_lastAwakeMs;
    QList<Showing> m_showings;   // what's up, and today's songs that haven't reached the minimum
};

} // namespace visualis

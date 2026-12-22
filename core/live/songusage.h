#pragma once

#include "live/liveitem.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

class LiveState;

// Whether they're the same song from the same service, whatever its details were at the time.
inline bool sameSong(const LayerSong &a, const LayerSong &b) { return a.id == b.id && a.service == b.service; }

// The songs whose lyrics the audience output draws, each once, given that the output is on. None
// while black or the logo covers it.
QList<LayerSong> readableSongs(const LiveState &live);

// The usage day a song shown at `local`, a local time, counts for. It runs from 4:00 in the morning to
// 4:00 the next, so a service that goes past midnight is all one day.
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
    QDateTime shownAt;   // when it first came up
    QDate day;           // usageDay(shownAt)
    QString library;     // as in ShownSong
    LayerSong song;
};

// Decides when a shown song counts as used: once the audience could read it for kMinimumMs in total,
// in one service on one usage day. An accidental click then doesn't count. A song that stays up as
// the next day starts belongs to the day it came up.
//
// It reports a song again when the song leaves and comes back for another kMinimumMs. The library
// keeps one entry per song, service and day (songusagestore.h), so that adds nothing, unless the
// operator removed the entry, for example after a rehearsal.
class SongUsageCounter
{
public:
    static constexpr int kMinimumMs = 10'000;
    explicit SongUsageCounter(int minimumMs = kMinimumMs) : m_minimumMs(minimumMs) {}

    // `shown` is what the audience can read from `now` on, and `now` is local time. Returns the
    // songs that reached the minimum since the last call.
    QList<SongUsage> update(const QList<ShownSong> &shown, const QDateTime &now);
    // How long after the last update() the next song reaches the minimum, if all stays as it is.
    std::optional<int> msToNext() const;

private:
    struct Showing {
        ShownSong song;
        QDateTime began;
        qint64 ms = 0;
        bool up = true;
        bool counted = false;
    };

    int m_minimumMs;
    QDateTime m_last;
    QList<Showing> m_showings;   // what's up, and today's songs that haven't reached the minimum
};

} // namespace visualis

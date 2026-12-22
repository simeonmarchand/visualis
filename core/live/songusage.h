#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

class LiveState;

// A song whose lyrics the audience can read, with its details as they are now.
struct ShownSong {
    QString library;   // the folder of the library it came from
    QUuid service;     // null when it came from no service
    QUuid song;
    QString title;
    QString authors;
    QString ccliNumber;

    bool sameAs(const ShownSong &other) const
    {
        return song == other.song && service == other.service && library == other.library;
    }
};

// One use of a song (GLOSSARY.md "Song usage entry", #378).
struct SongUsage {
    QUuid id;
    QDateTime shownAt;   // when it first came up
    QDate day;           // the local day of shownAt
    ShownSong song;
};

// Follows which songs' lyrics are in the live layers, since the live item alone doesn't say: a media
// item leaves the last song's text up, and a song can render as a lower third.
class AudienceSongs
{
public:
    // Call after every LiveState::changed(). `library` is the open library's folder.
    void follow(const LiveState &live, const QString &library);
    // The songs whose lyrics the audience output draws, each once, given that the output is on.
    // None while black or the logo covers it.
    QList<ShownSong> readable(const LiveState &live) const;
    // The songs in the text and lower-third layers, even while cleared or covered.
    QList<ShownSong> inLayers() const;

private:
    static std::optional<ShownSong> songOf(const LiveState &live, const std::optional<ShownSong> &before,
                                           const QString &library);

    std::optional<ShownSong> m_content;      // the song the text layer shows, even while cleared
    std::optional<ShownSong> m_lowerThird;   // the same for the lower-third layer
};

// Decides when a shown song counts as used: once the audience could read it for kMinimumMs in total,
// in one service on one local day. An accidental click then doesn't count. A song that stays up past
// midnight belongs to the day it came up.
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

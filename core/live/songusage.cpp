#include "live/songusage.h"

#include "live/livestate.h"

#include <algorithm>

namespace visualis {

namespace {

bool hasMainText(const Content &content)
{
    return !content.regions.value(kMainRegionId).text.trimmed().isEmpty();
}

} // namespace

QList<LayerSong> readableSongs(const LiveState &live)
{
    QList<LayerSong> songs;
    if (live.cover() != LiveState::Cover::None)
        return songs;
    const Content content = live.content(), lowerThird = live.lowerThird();
    if (content.song && !live.textCleared() && hasMainText(content))
        songs << *content.song;
    if (lowerThird.song && !live.lowerThirdCleared() && lowerThird.showsOnMain() && hasMainText(lowerThird)
        && (songs.isEmpty() || !sameSong(songs.first(), *lowerThird.song)))
        songs << *lowerThird.song;
    return songs;
}

QDate usageDay(const QDateTime &local)
{
    // Uses the local clock time, because subtracting hours gives the wrong result when daylight
    // saving time starts or ends.
    return local.time().hour() < 4 ? local.date().addDays(-1) : local.date();
}

QList<SongUsage> SongUsageCounter::update(const QList<ShownSong> &shown, const QDateTime &now)
{
    const qint64 elapsed = m_last.isValid() ? std::max<qint64>(0, m_last.msecsTo(now)) : 0;
    m_last = now;

    QList<SongUsage> used;
    for (Showing &s : m_showings) {
        if (!s.up || s.counted)
            continue;
        s.ms += elapsed;
        if (s.ms >= m_minimumMs) {
            s.counted = true;
            used << SongUsage{QUuid::createUuid(), s.began, usageDay(s.began), s.song.library, s.song.song};
        }
    }

    QList<Showing> next;
    for (const ShownSong &song : shown) {
        const auto same = std::find_if(m_showings.begin(), m_showings.end(), [&](const Showing &s) {
            return s.song.sameAs(song) && (s.up || usageDay(s.began) == usageDay(now));
        });
        Showing showing{song, now};
        if (same != m_showings.end()) {
            showing = *same;
            showing.song = song;   // its details may have been edited
            showing.up = true;
            m_showings.erase(same);
        }
        next << showing;
    }
    for (Showing &s : m_showings) {
        s.up = false;
        if (!s.counted && usageDay(s.began) == usageDay(now))
            next << s;
    }
    m_showings = next;
    return used;
}

std::optional<int> SongUsageCounter::msToNext() const
{
    std::optional<int> least;
    for (const Showing &s : m_showings) {
        if (s.up && !s.counted)
            least = std::min(least.value_or(m_minimumMs), int(m_minimumMs - s.ms));
    }
    return least;
}

} // namespace visualis

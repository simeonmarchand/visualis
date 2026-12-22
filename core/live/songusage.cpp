#include "live/songusage.h"

#include "live/livestate.h"

#include <algorithm>

namespace visualis {

namespace {

bool hasMainText(const Content &content)
{
    return !content.regions.value(QStringLiteral("main")).text.trimmed().isEmpty();
}

} // namespace

std::optional<ShownSong> AudienceSongs::songOf(const LiveState &live, const std::optional<ShownSong> &before,
                                               const QString &library)
{
    const LiveItem &item = live.item();
    if (item.song.id.isNull() || (item.source && item.source->kind != ServiceItem::Kind::Song))
        return std::nullopt;
    ShownSong song{library, live.liveServiceId(), item.song.id, item.song.title, item.song.credits.authors,
                   item.song.credits.ccliNumber};
    // A song that stays up while another library opens still belongs to its own.
    if (before && before->song == song.song && before->service == song.service && !before->library.isEmpty())
        song.library = before->library;
    return song;
}

void AudienceSongs::follow(const LiveState &live, const QString &library)
{
    if (!live.hasSlide()) {
        m_content.reset();   // with no slide the text layer empties, and the lower third stays
        return;
    }
    const LiveSlide &slide = live.slides()[live.slideIndex()];
    if (slide.content)
        m_content = songOf(live, m_content, library);
    if (slide.lowerThird)
        m_lowerThird = songOf(live, m_lowerThird, library);
}

QList<ShownSong> AudienceSongs::readable(const LiveState &live) const
{
    QList<ShownSong> songs;
    if (live.cover() != LiveState::Cover::None)
        return songs;
    if (m_content && !live.textCleared() && hasMainText(live.content()))
        songs << *m_content;
    if (m_lowerThird && !live.lowerThirdCleared() && live.lowerThird().showsOnMain() && hasMainText(live.lowerThird())
        && (songs.isEmpty() || !songs.first().sameAs(*m_lowerThird)))
        songs << *m_lowerThird;
    return songs;
}

QList<ShownSong> AudienceSongs::inLayers() const
{
    QList<ShownSong> songs;
    for (const std::optional<ShownSong> &song : {m_content, m_lowerThird}) {
        if (song)
            songs << *song;
    }
    return songs;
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
            used << SongUsage{QUuid::createUuid(), s.began, s.began.date(), s.song};
        }
    }

    QList<Showing> next;
    for (const ShownSong &song : shown) {
        const auto same = std::find_if(m_showings.begin(), m_showings.end(), [&](const Showing &s) {
            return s.song.sameAs(song) && (s.up || s.began.date() == now.date());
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
        if (!s.counted && s.began.date() == now.date())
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

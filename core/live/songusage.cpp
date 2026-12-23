#include "live/songusage.h"

#include "live/livestate.h"

#include <algorithm>

namespace visualis {

namespace {

bool hasMainText(const Content &content)
{
    return !content.regions.value(kMainRegionId).text.trimmed().isEmpty();
}

QJsonObject songUsageToJson(const SongUsage &u)
{
    return {{"id", u.id.toString(QUuid::WithoutBraces)},
            {"shownAt", u.shownAt.toUTC().toString(Qt::ISODateWithMs)},
            {"lastShownAt", u.lastShownAt.toUTC().toString(Qt::ISODateWithMs)},
            {"day", u.day.toString(Qt::ISODate)},
            {"serviceId", u.song.service.isNull() ? QString() : u.song.service.toString(QUuid::WithoutBraces)},
            {"songId", u.song.id.toString(QUuid::WithoutBraces)},
            {"title", u.song.title},
            {"authors", u.song.authors},
            {"ccliNumber", u.song.ccliNumber}};
}

std::optional<SongUsage> songUsageFromJson(const QJsonValue &json, QString *problem)
{
    const QUuid id = QUuid::fromString(json["id"].toString());
    if (id.isNull()) {
        *problem = QStringLiteral("it has no id");
        return std::nullopt;
    }
    const auto time = [&json](const char *key) {
        return QDateTime::fromString(json[QLatin1StringView(key)].toString(), Qt::ISODateWithMs).toUTC();
    };
    // A time outside these years can't be written as ISO text, which is how the library stores it.
    const auto usable = [](const QDateTime &t) {
        return t.isValid() && t.date().year() >= 1 && t.date().year() <= 9999;
    };
    // The entry is still usable when these fields can't be read.
    QStringList unread;
    const auto text = [&json, &unread](const char *key, const QString &name) {
        const QJsonValue value = json[QLatin1StringView(key)];
        if (!value.isString() && !value.isUndefined() && !value.isNull())
            unread << name;
        return value.toString();
    };
    const QJsonValue service = json["serviceId"];   // "" for a song shown outside a service
    const SongUsage u{.id = id,
                      .shownAt = time("shownAt"),
                      .lastShownAt = time("lastShownAt"),
                      .day = QDate::fromString(json["day"].toString(), Qt::ISODate),
                      .library = {},
                      .song = {.id = QUuid::fromString(json["songId"].toString()),
                               .service = QUuid::fromString(service.toString()),
                               .title = json["title"].toString(),
                               .authors = text("authors", QStringLiteral("authors")),
                               .ccliNumber = text("ccliNumber", QStringLiteral("CCLI number"))}};
    if (u.song.id.isNull())
        *problem = QStringLiteral("it doesn't say which song was used");
    else if (u.song.service.isNull() && service != QLatin1StringView(""))
        *problem = QStringLiteral("its service can't be read");
    // The last time is before the first if the computer's clock was set back in between.
    else if (!u.day.isValid() || !usable(u.shownAt) || !usable(u.lastShownAt))
        *problem = QStringLiteral("its day or times can't be read");
    else if (!json["title"].isString())
        *problem = QStringLiteral("it has no title");
    if (!problem->isEmpty())
        return std::nullopt;
    if (!unread.isEmpty())
        *problem = QStringLiteral("its %1 can't be read").arg(unread.join(QStringLiteral(" and ")));
    return u;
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

const JsonListKind<SongUsage> &exportedSongUsage()
{
    static const JsonListKind<SongUsage> kind{QStringLiteral("song usage entry"), QStringLiteral("song usage entries"),
                                              songUsageToJson, songUsageFromJson};
    return kind;
}

QList<SongUsage> SongUsageCounter::update(const QList<ShownSong> &shown, const QDateTime &now, qint64 awakeMs)
{
    const qint64 elapsed = awakeMs - m_lastAwakeMs.value_or(awakeMs);
    m_lastAwakeMs = awakeMs;
    const QDate today = usageDay(now);

    QList<SongUsage> used;
    for (Showing &s : m_showings) {
        if (!s.up || s.counted)
            continue;
        s.ms += elapsed;
        if (s.ms >= m_minimumMs) {
            s.counted = true;
            used << SongUsage{QUuid::createUuid(), s.began, s.cameUp, s.day, s.song.library, s.song.song};
        }
    }

    QList<Showing> next;
    for (const ShownSong &song : shown) {
        const auto same = std::find_if(m_showings.begin(), m_showings.end(), [&](const Showing &s) {
            return s.song.sameAs(song) && (s.up || s.day == today);
        });
        Showing showing{song, now.toUTC(), now.toUTC(), today};
        if (same != m_showings.end()) {
            showing = *same;
            showing.song = song;   // its details may have been edited
            if (!showing.up)
                showing.cameUp = now.toUTC();
            showing.up = true;
            m_showings.erase(same);
        }
        next << showing;
    }
    for (Showing &s : m_showings) {
        s.up = false;
        if (!s.counted && s.day == today)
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

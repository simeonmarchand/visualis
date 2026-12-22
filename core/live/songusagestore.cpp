#include "live/songusagestore.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace visualis {

namespace {

// Never null, since Qt binds a null QString as NULL.
QString text(const QString &s) { return s.isNull() ? QStringLiteral("") : s; }
QString key(const QUuid &id) { return id.isNull() ? QStringLiteral("") : id.toString(QUuid::WithoutBraces); }
QString timestamp(const QDateTime &t) { return t.toUTC().toString(Qt::ISODateWithMs); }

} // namespace

SongUsageWrite addSongUsage(Library &library, const QList<SongUsage> &used, Library::Transaction::Lock lock)
{
    Library::Transaction tx(library, lock);
    if (!tx.ok())
        return {tx.error(), tx.busy()};
    QSqlQuery q(library.database());
    if (!q.prepare("INSERT INTO song_usage (id, shown_at, day, service_id, song_id, title, authors, ccli_number)"
                   " VALUES (?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT (day, service_id, song_id) DO NOTHING"))
        return {q.lastError().text()};
    for (const SongUsage &u : used) {
        for (const QString &value : {key(u.id), timestamp(u.shownAt), u.day.toString(Qt::ISODate), key(u.song.service),
                                     key(u.song.song), text(u.song.title), text(u.song.authors), text(u.song.ccliNumber)})
            q.addBindValue(value);
        if (!q.exec())
            return {q.lastError().text()};
    }
    return {tx.commit()};
}

SongUsageWrite removeSongUsage(Library &library, const QUuid &id)
{
    QSqlQuery q(library.database());
    if (!q.prepare("DELETE FROM song_usage WHERE id = ?"))
        return {q.lastError().text()};
    q.addBindValue(key(id));
    const Library::WriteNow w = Library::writeNow(library.database(), q);
    return {w.error, w.busy()};
}

SongUsageList songUsage(const Library &library, const QDate &from, const QDate &to)
{
    QSqlQuery q(library.database());
    if (!q.prepare("SELECT u.id, u.shown_at, u.day, u.service_id, u.song_id, u.title, u.authors,"
                   " CASE WHEN u.ccli_number <> '' THEN u.ccli_number ELSE coalesce(song.ccli_number, '') END,"
                   " coalesce(service.title, '')"
                   " FROM song_usage u LEFT JOIN song ON song.id = u.song_id"
                   " LEFT JOIN service ON service.id = u.service_id"
                   " WHERE u.day BETWEEN ? AND ? ORDER BY u.shown_at, u.title"))
        return {{}, q.lastError().text()};
    q.addBindValue(from.toString(Qt::ISODate));
    q.addBindValue(to.toString(Qt::ISODate));
    if (!q.exec())
        return {{}, q.lastError().text()};
    SongUsageList list;
    while (q.next()) {
        SongUsage u;
        u.id = QUuid::fromString(q.value(0).toString());
        u.shownAt = QDateTime::fromString(q.value(1).toString(), Qt::ISODateWithMs);
        u.day = QDate::fromString(q.value(2).toString(), Qt::ISODate);
        u.song = {library.folder(), QUuid::fromString(q.value(3).toString()), QUuid::fromString(q.value(4).toString()),
                  q.value(5).toString(), q.value(6).toString(), q.value(7).toString()};
        list.entries << SongUsageEntry{u, q.value(8).toString()};
    }
    if (q.lastError().isValid())
        return {{}, q.lastError().text()};
    return list;
}

bool songUsedSince(const Library &library, const ShownSong &song, const QDateTime &since)
{
    QSqlQuery q(library.database());
    if (!q.prepare("SELECT 1 FROM song_usage WHERE song_id = ? AND service_id = ? AND shown_at >= ? LIMIT 1"))
        return false;
    q.addBindValue(key(song.song));
    q.addBindValue(key(song.service));
    q.addBindValue(timestamp(since));
    return q.exec() && q.next();
}

} // namespace visualis

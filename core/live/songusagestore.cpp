#include "live/songusagestore.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace visualis {

namespace {

// Never returns a null QString, since Qt binds one as NULL.
QString text(const QString &s) { return s.isNull() ? QStringLiteral("") : s; }
QString key(const QUuid &id) { return id.isNull() ? QStringLiteral("") : id.toString(QUuid::WithoutBraces); }
QString timestamp(const QDateTime &t) { return t.toUTC().toString(Qt::ISODateWithMs); }
Library::WriteNow failed(const QString &error) { return {Library::WriteNow::Outcome::Failed, error}; }

} // namespace

Library::WriteNow addSongUsage(Library &library, const QList<SongUsage> &used, Library::Transaction::Lock lock)
{
    Library::Transaction tx(library, lock);
    if (!tx.ok())
        return {tx.busy() ? Library::WriteNow::Outcome::Busy : Library::WriteNow::Outcome::Failed, tx.error()};
    QSqlQuery q(library.database());
    if (!q.prepare("INSERT INTO song_usage (id, shown_at, last_shown_at, day, service_id, song_id, title, authors,"
                   " ccli_number) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT (day, service_id, song_id)"
                   " DO UPDATE SET last_shown_at = max(last_shown_at, excluded.last_shown_at)"))
        return failed(q.lastError().text());
    for (const SongUsage &u : used) {
        for (const QString &value : {key(u.id), timestamp(u.shownAt), timestamp(u.shownAt), u.day.toString(Qt::ISODate),
                                     key(u.song.service), key(u.song.id), text(u.song.title), text(u.song.authors),
                                     text(u.song.ccliNumber)})
            q.addBindValue(value);
        if (!q.exec())
            return failed(q.lastError().text());
    }
    if (const QString error = tx.commit(); !error.isEmpty())
        return failed(error);
    return {};
}

Library::WriteNow removeSongUsage(Library &library, const QUuid &id)
{
    QSqlQuery q(library.database());
    if (!q.prepare("DELETE FROM song_usage WHERE id = ?"))
        return failed(q.lastError().text());
    q.addBindValue(key(id));
    return Library::writeNow(library.database(), q);
}

SongUsageList songUsage(const Library &library, const QDate &from, const QDate &to)
{
    QSqlQuery q(library.database());
    if (!q.prepare("SELECT u.id, u.shown_at, u.day, u.service_id, u.song_id, u.title, u.authors,"
                   " CASE WHEN u.ccli_number <> '' THEN u.ccli_number ELSE coalesce(song.ccli_number, '') END,"
                   " coalesce(service.title, ''), u.last_shown_at"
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
        u.library = library.folder();
        u.song = {QUuid::fromString(q.value(4).toString()), QUuid::fromString(q.value(3).toString()),
                  q.value(5).toString(), q.value(6).toString(), q.value(7).toString()};
        list.entries << SongUsageEntry{u, q.value(8).toString(),
                                       QDateTime::fromString(q.value(9).toString(), Qt::ISODateWithMs)};
    }
    if (q.lastError().isValid())
        return {{}, q.lastError().text()};
    return list;
}

} // namespace visualis

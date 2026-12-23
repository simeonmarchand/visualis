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

// Reads an entry from a row that starts with id, shown_at, last_shown_at, day, service_id, song_id,
// title, authors, ccli_number.
SongUsage usageFromRow(const QSqlQuery &q, const Library &library)
{
    const auto time = [&q](int column) { return QDateTime::fromString(q.value(column).toString(), Qt::ISODateWithMs); };
    return {.id = QUuid::fromString(q.value(0).toString()),
            .shownAt = time(1),
            .lastShownAt = time(2),
            .day = QDate::fromString(q.value(3).toString(), Qt::ISODate),
            .library = library.folder(),
            .song = {.id = QUuid::fromString(q.value(5).toString()),
                     .service = QUuid::fromString(q.value(4).toString()),
                     .title = q.value(6).toString(),
                     .authors = q.value(7).toString(),
                     .ccliNumber = q.value(8).toString()}};
}

// Inserts all the entries or none. `onConflict` is the SQL for an entry the library already has.
// The result's rowsAffected is the number of entries added or updated.
Library::WriteNow insertUsage(Library &library, const QList<SongUsage> &used, const QString &onConflict,
                              Library::Transaction::Lock lock)
{
    Library::Transaction tx(library, lock);
    if (!tx.ok())
        return {tx.busy() ? Library::WriteNow::Outcome::Busy : Library::WriteNow::Outcome::Failed, tx.error()};
    QSqlQuery q(library.database());
    if (!q.prepare("INSERT INTO song_usage (id, shown_at, last_shown_at, day, service_id, song_id, title, authors,"
                   " ccli_number) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) " + onConflict))
        return failed(q.lastError().text());
    Library::WriteNow written;
    for (const SongUsage &u : used) {
        for (const QString &value : {key(u.id), timestamp(u.shownAt), timestamp(u.lastShownAt), u.day.toString(Qt::ISODate),
                                     key(u.song.service), key(u.song.id), text(u.song.title), text(u.song.authors),
                                     text(u.song.ccliNumber)})
            q.addBindValue(value);
        if (!q.exec())
            return failed(q.lastError().text());
        written.rowsAffected += q.numRowsAffected();
    }
    if (const QString error = tx.commit(); !error.isEmpty())
        return failed(error);
    return written;
}

} // namespace

Library::WriteNow addSongUsage(Library &library, const QList<SongUsage> &used, Library::Transaction::Lock lock)
{
    return insertUsage(library, used,
                       "ON CONFLICT (day, service_id, song_id)"
                       " DO UPDATE SET last_shown_at = max(last_shown_at, excluded.last_shown_at)",
                       lock);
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
    if (!q.prepare("SELECT u.id, u.shown_at, u.last_shown_at, u.day, u.service_id, u.song_id, u.title, u.authors,"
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
    while (q.next())
        list.entries << SongUsageEntry{usageFromRow(q, library), q.value(9).toString()};
    if (q.lastError().isValid())
        return {{}, q.lastError().text()};
    return list;
}

SavedList<SongUsage> recordedSongUsage(const Library &library)
{
    SavedList<SongUsage> list;
    QSqlQuery q(library.database());
    if (q.exec("SELECT id, shown_at, last_shown_at, day, service_id, song_id, title, authors, ccli_number"
               " FROM song_usage ORDER BY shown_at, title, id")) {
        while (q.next())
            list.items << usageFromRow(q, library);
    }
    if (q.lastError().isValid())
        return {{}, {}, {}, QStringLiteral("The song usage entries couldn't be read: %1").arg(q.lastError().text())};
    return list;
}

AddedToSavedList importSongUsage(Library &library, const QList<SongUsage> &entries)
{
    AddedToSavedList result;
    // This has no conflict target, so it also skips an entry whose id the library already has.
    const Library::WriteNow w =
        insertUsage(library, entries, "ON CONFLICT DO NOTHING", Library::Transaction::Lock::NowOrBusy);
    if (!w.ok()) {
        result.error = w.busy() ? QStringLiteral("the library is in use by another program") : w.error;
        return result;
    }
    result.added = w.rowsAffected;
    result.alreadyThere = int(entries.size()) - result.added;
    return result;
}

} // namespace visualis

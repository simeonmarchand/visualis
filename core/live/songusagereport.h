#pragma once

#include "live/songusagestore.h"

#include <QByteArray>
#include <QStringList>

#include <functional>

namespace visualis {

// The song usage report (#378) has one row per song, for a church that reports its songs to CCLI. A
// person reads it and copies from it. CCLI doesn't define its format.

struct SongUsageRow {
    QUuid song;
    // From the song's newest entry that has them.
    QString title;
    QString authors;
    QString ccliNumber;   // empty when the operator has to look it up
    QList<SongUsageEntry> uses;   // oldest first
};

// Groups `entries`, which are ordered oldest first, by song and sorts the rows by title.
QList<SongUsageRow> songUsageRows(const QList<SongUsageEntry> &entries);

// The row's days, each listed once as `format` writes it, with "(2)" after a day with two uses.
QStringList usageDates(const SongUsageRow &row, const std::function<QString(const QDate &)> &format);

// Returns the row's title, authors, CCLI number and count, in the order of the CSV file's columns. A missing number is
// given as "No CCLI number".
QStringList songUsageColumns(const SongUsageRow &row);

// Returns the rows as CSV (RFC 4180) in UTF-8, with songUsageColumns and the dates. The file
// starts with a byte order mark, because Excel misreads accented letters without one. A field that a
// spreadsheet would run as a formula gets a leading apostrophe, since titles can come from imported
// files.
QByteArray songUsageCsv(const QList<SongUsageRow> &rows);

} // namespace visualis

#pragma once

#include "live/songusagestore.h"

#include <QByteArray>
#include <QStringList>

#include <functional>

namespace visualis {

// The song usage report (#378): one row per song, for a church that reports its songs to CCLI. It's
// a list for a person to read and copy from, not a format CCLI defines.

struct SongUse {
    QUuid id;            // the entry's
    QDateTime shownAt;   // UTC
    QDate day;
    QUuid service;         // null when it was shown outside a service
    QString serviceTitle;  // empty for none or a deleted one
};
struct SongUsageRow {
    QUuid song;
    // From the song's newest entry that has them.
    QString title;
    QString authors;
    QString ccliNumber;   // empty when the operator has to look it up
    QList<SongUse> uses;  // oldest first
};

// Groups `entries`, oldest first, by song and sorts the rows by title.
QList<SongUsageRow> songUsageRows(const QList<SongUsageEntry> &entries);

// The row's days, each once as `format` writes it, with "(2)" after a day with two uses.
QStringList usageDates(const SongUsageRow &row, const std::function<QString(const QDate &)> &format);

// What a row without a CCLI number shows in its place.
QString noCcliNumberText();

// The rows as CSV (RFC 4180) in UTF-8. It starts with a byte order mark, without which Excel reads
// accented letters wrong. A field that a spreadsheet would run as a formula gets a leading
// apostrophe, since titles can come from imported files.
QByteArray songUsageCsv(const QList<SongUsageRow> &rows);

} // namespace visualis

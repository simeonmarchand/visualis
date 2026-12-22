#include "live/songusagereport.h"

#include <QCoreApplication>
#include <QHash>

#include <algorithm>

namespace visualis {

namespace {

QString csvField(QString s)
{
    if (!s.isEmpty() && QStringLiteral("=+-@\t\r").contains(s.front()))
        s.prepend('\'');
    if (std::none_of(s.cbegin(), s.cend(), [](QChar c) { return c == ',' || c == '"' || c == '\r' || c == '\n'; }))
        return s;
    return '"' + s.replace('"', QStringLiteral("\"\"")) + '"';
}

QString csvLine(const QStringList &fields)
{
    QStringList out;
    for (const QString &f : fields)
        out << csvField(f);
    return out.join(',') + QStringLiteral("\r\n");
}

} // namespace

QList<SongUsageRow> songUsageRows(const QList<SongUsageEntry> &entries)
{
    QList<SongUsageRow> rows;
    QHash<QUuid, qsizetype> rowOf;
    for (const SongUsageEntry &e : entries) {
        const ShownSong &song = e.usage.song;
        if (!rowOf.contains(song.song)) {
            rowOf[song.song] = rows.size();
            rows << SongUsageRow{.song = song.song};
        }
        SongUsageRow &row = rows[rowOf[song.song]];
        for (const auto &[to, from] : {std::pair{&row.title, &song.title}, {&row.authors, &song.authors},
                                       {&row.ccliNumber, &song.ccliNumber}}) {
            if (!from->isEmpty())
                *to = *from;
        }
        row.uses << SongUse{e.usage.id, e.usage.shownAt, e.usage.day, song.service, e.serviceTitle};
    }
    std::stable_sort(rows.begin(), rows.end(), [](const SongUsageRow &a, const SongUsageRow &b) {
        return a.title.localeAwareCompare(b.title) < 0;
    });
    return rows;
}

QStringList usageDates(const SongUsageRow &row, const std::function<QString(const QDate &)> &format)
{
    QStringList dates;
    for (qsizetype i = 0; i < row.uses.size();) {
        const QDate day = row.uses[i].day;
        qsizetype end = i;
        while (end < row.uses.size() && row.uses[end].day == day)
            ++end;
        dates << (end - i == 1 ? format(day) : QStringLiteral("%1 (%2)").arg(format(day)).arg(end - i));
        i = end;
    }
    return dates;
}

QString noCcliNumberText()
{
    return QCoreApplication::translate("SongUsageReport", "No CCLI number");
}

QByteArray songUsageCsv(const QList<SongUsageRow> &rows)
{
    const auto tr = [](const char *s) { return QCoreApplication::translate("SongUsageReport", s); };
    QString csv = QChar(QChar::ByteOrderMark)
                  + csvLine({tr("Title"), tr("Authors"), tr("CCLI song number"), tr("Times used"), tr("Dates")});
    for (const SongUsageRow &row : rows) {
        csv += csvLine({row.title, row.authors, row.ccliNumber.isEmpty() ? noCcliNumberText() : row.ccliNumber,
                        QString::number(row.uses.size()),
                        usageDates(row, [](const QDate &d) { return d.toString(Qt::ISODate); }).join(QStringLiteral("; "))});
    }
    return csv.toUtf8();
}

} // namespace visualis

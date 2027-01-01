#include "library/songusagereportqml.h"

#include "library/songlibrary.h"

#include <QDir>
#include <QLocale>
#include <QQmlEngine>
#include <QSaveFile>

using namespace visualis;

namespace {

// The local time of `at` on usage day `day`, such as "10:20 AM" or "12:30 AM (the next day)".
QString timeText(const QDateTime &at, const QDate &day)
{
    const QDateTime local = at.toLocalTime();
    const QString time = QLocale().toString(local.time(), QLocale::ShortFormat);
    return local.date() > day ? SongUsageReport::tr("%1 (the next day)").arg(time) : time;
}

// Such as "Sun, Dec 20, 2026, 8:15 AM, last at 10:20 AM · Sunday Morning". It has both times so that
// the operator can tell a song that was only rehearsed from one that was also sung.
QString useText(const SongUsageEntry &use)
{
    const QDate day = use.usage.day;
    const QString first = timeText(use.usage.shownAt, day), last = timeText(use.usage.lastShownAt, day);
    QString when = SongUsageReport::tr("%1, %2").arg(day.toString(QStringLiteral("ddd, MMM d, yyyy")), first);
    if (last != first)
        when = SongUsageReport::tr("%1, last at %2").arg(when, last);
    const QString where = use.usage.song.service.isNull() ? SongUsageReport::tr("outside a service")
                          : use.serviceTitle.isEmpty()    ? SongUsageReport::tr("a deleted service")
                                                          : use.serviceTitle;
    return SongUsageReport::tr("%1 · %2").arg(when, where);
}

QVariantList songMaps(const QList<SongUsageRow> &rows)
{
    QVariantList list;
    for (const SongUsageRow &row : rows) {
        QVariantList entries;
        for (const SongUsageEntry &use : row.uses)
            entries << QVariantMap{{"id", use.usage.id.toString(QUuid::WithoutBraces)}, {"text", useText(use)},
                                   {"inService", !use.usage.song.service.isNull()}};
        const QStringList dates = usageDates(row, [](const QDate &d) { return d.toString(QStringLiteral("MMM d, yyyy")); });
        list << QVariantMap{{"songId", row.song.toString(QUuid::WithoutBraces)},
                            {"title", row.title},
                            {"authors", row.authors},
                            {"ccliNumber", row.ccliNumber},
                            {"uses", int(row.uses.size())},
                            {"dates", dates.join(QStringLiteral("; "))},
                            {"entries", entries}};
    }
    return list;
}

} // namespace

SongUsageReport::SongUsageReport(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    connect(songs, &SongLibrary::libraryChanged, this, &SongUsageReport::load);
    connect(songs, &SongLibrary::itemsImported, this, &SongUsageReport::load);
}

SongUsageReport *SongUsageReport::create(QQmlEngine *qml, QJSEngine *)
{
    return new SongUsageReport(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void SongUsageReport::reset()
{
    m_to = QDate::currentDate();
    m_from = m_to.addMonths(-kMonths);
    load();
}

bool SongUsageReport::setRange(const QString &from, const QString &to)
{
    const QDate first = QDate::fromString(from.trimmed(), Qt::ISODate), last = QDate::fromString(to.trimmed(), Qt::ISODate);
    if (!first.isValid() || !last.isValid()) {
        setMessage(tr("Type both dates as year-month-day, such as 2026-12-20."));
        return false;
    }
    if (first > last) {
        setMessage(tr("The first date is after the last one."));
        return false;
    }
    m_from = first;
    m_to = last;
    load();
    return true;
}

void SongUsageReport::load()
{
    if (!m_from.isValid())
        return;   // the report hasn't been opened
    const Library *library = m_songs ? m_songs->library() : nullptr;
    const SongUsageList list = library ? songUsage(*library, m_from, m_to) : SongUsageList{};
    m_rows = songUsageRows(list.entries);
    m_songList = songMaps(m_rows);
    setMessage(list.error.isEmpty() ? QString() : tr("The song usage couldn't be read: %1").arg(list.error));
    emit changed();
}

bool SongUsageReport::remove(const QString &entryId)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library) {
        setMessage(tr("The library isn't open, so the entry can't be removed."));
        return false;
    }
    if (const Library::WriteNow w = removeSongUsage(*library, QUuid::fromString(entryId)); !w.ok()) {
        setMessage(w.busy() ? tr("Couldn't remove the entry: the library is in use by another program. Try again.")
                          : tr("Couldn't remove the entry: %1").arg(w.error));
        return false;
    }
    load();
    return true;
}

QString SongUsageReport::rowText(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return {};
    const SongUsageRow &song = m_rows[row];
    // A tab or a new line in a name would start another column or row.
    return QStringList{song.title.simplified(), song.authors.simplified(),
                       song.ccliNumber.isEmpty() ? tr("No CCLI number") : song.ccliNumber.simplified(),
                       QString::number(song.uses.size())}
        .join(u'\t');
}

QString SongUsageReport::allText() const
{
    QStringList lines;
    for (int row = 0; row < m_rows.size(); ++row)
        lines << rowText(row);
    return lines.join(u'\n');
}

QString SongUsageReport::suggestedFileName() const
{
    return tr("Song usage %1 to %2.csv").arg(from(), to());
}

bool SongUsageReport::saveCsv(const QUrl &file)
{
    if (m_worker || !file.isLocalFile())
        return false;
    const QString path = file.toLocalFile();
    // Runs on a worker, because a slow network or cloud folder would block the operator window.
    auto error = std::make_shared<QString>();
    m_worker = std::make_unique<LibraryWorker>([error, path, csv = songUsageCsv(m_rows)](const std::atomic_bool &) {
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(csv) != csv.size() || !out.commit())
            *error = out.errorString();
    });
    connect(m_worker.get(), &LibraryWorker::finished, this, [this, error, path] {
        m_worker.reset();   // the job has returned: no wait
        if (error->isEmpty())
            setMessage({}, tr("Saved to %1").arg(QDir::toNativeSeparators(path)));
        else
            setMessage(tr("Couldn't save the CSV file: %1").arg(*error));
    });
    setMessage({});
    return true;
}

QString SongUsageReport::summary() const
{
    if (m_rows.isEmpty())
        return {};
    int uses = 0, unnumbered = 0;
    for (const SongUsageRow &row : m_rows) {
        uses += int(row.uses.size());
        unnumbered += row.ccliNumber.isEmpty();
    }
    QString text = tr("%1, used %2.").arg(countText(int(m_rows.size()), tr("%1 song"), tr("%1 songs")),
                                          countText(uses, tr("%1 time"), tr("%1 times")));
    if (unnumbered > 0)
        text += u' ' + countText(unnumbered, tr("%1 has no CCLI number."), tr("%1 have no CCLI number."));
    return text;
}

void SongUsageReport::setMessage(const QString &problem, const QString &saved)
{
    m_problem = problem;
    m_saved = saved;
    emit messageChanged();
}

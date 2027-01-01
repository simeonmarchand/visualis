#include "scripture/apibibletext.h"

#include "library/libraryfiles.h"
#include "scripture/books.h"
#include "scripture/bundledsource.h"
#include "scripture/rangebounds.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>

#include <algorithm>

namespace visualis {

namespace {

constexpr int kVersion = 1;   // the file's user_version
constexpr int kRecordDays = 90;   // how long it's remembered that a chapter was here once
constexpr char kBusyTimeout[] = "QSQLITE_BUSY_TIMEOUT=1000";   // for another program's lock

// Locked while the file is open. On macOS, SQLite returns an I/O error instead of waiting when another thread of this
// program has the file locked.
QMutex *fileMutex()
{
    static QMutex mutex;
    return &mutex;
}

QString chapterName(const QString &book, int chapter)
{
    return formatReference({VerseRange{book, chapter, {}, chapter, {}}});
}

QByteArray toJson(const QList<Verse> &verses)
{
    QJsonArray rows;
    for (const Verse &v : verses)
        rows << QJsonArray{v.verse, v.verseEnd, v.paragraph, v.text, v.markup};
    return QJsonDocument(rows).toJson(QJsonDocument::Compact);
}

QList<Verse> versesFrom(const QByteArray &json, const QString &book, int chapter)
{
    QList<Verse> out;
    const QJsonArray rows = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &row : rows) {
        Verse v{book, chapter, row[0].toInt(), row[1].toInt(), row[2].toBool(), row[3].toString(), row[4].toString()};
        v.missing = v.verse > 0 && v.text.isEmpty();
        out << v;
    }
    return out;
}

ApiBiblesFile::State stateFor(const QSqlError &error)
{
    return saysDamaged(error) ? ApiBiblesFile::State::Damaged : ApiBiblesFile::State::Unreadable;
}

// Reads the file's version through `q`.
ApiBiblesFile::State readVersion(QSqlQuery &q)
{
    if (!q.exec(QStringLiteral("PRAGMA user_version")) || !q.next())
        return stateFor(q.lastError());
    const int version = q.value(0).toInt();
    q.finish();
    return version > kVersion ? ApiBiblesFile::State::TooNew : ApiBiblesFile::State::Ok;
}

QSqlError replaceChapters(QSqlDatabase &db, const FetchedChapters &chapters)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS chapter (bible_id TEXT NOT NULL, book TEXT NOT NULL, "
                               "chapter INTEGER NOT NULL, fetched_at INTEGER NOT NULL, absent INTEGER NOT NULL, "
                               "verses BLOB, PRIMARY KEY (bible_id, book, chapter))"))
        || !q.exec(QStringLiteral("PRAGMA user_version = %1").arg(kVersion))
        || !q.exec(QStringLiteral("DELETE FROM chapter"))
        || !q.prepare(QStringLiteral("INSERT INTO chapter (bible_id, book, chapter, fetched_at, absent, verses) "
                                     "VALUES (?, ?, ?, ?, ?, ?)")))
        return q.lastError();
    for (auto it = chapters.cbegin(); it != chapters.cend(); ++it) {
        const QVariant verses = it->verses.isEmpty() ? QVariant(QMetaType(QMetaType::QByteArray)) : QVariant(toJson(it->verses));
        const QVariantList values{it.key().bibleId, it.key().book, it.key().chapter, it->fetchedAt.toSecsSinceEpoch(),
                                  it->absent ? 1 : 0, verses};
        for (qsizetype i = 0; i < values.size(); ++i)
            q.bindValue(int(i), values[i]);
        if (!q.exec())
            return q.lastError();
    }
    return {};
}

} // namespace

TextAge textAge(const QDateTime &fetchedAt, const QDateTime &now)
{
    if (!fetchedAt.isValid() || fetchedAt.addDays(kTextExpiredDays) <= now)
        return TextAge::Expired;
    // A time in the future means that the clock was wrong, so the text may be older than its date says.
    return fetchedAt.addDays(kTextDueDays) <= now || fetchedAt > now.addDays(1) ? TextAge::Due : TextAge::Fresh;
}

bool deleteOldText(FetchedChapters &chapters, const QDateTime &now)
{
    bool deleted = false;
    for (FetchedChapter &chapter : chapters) {
        if (!chapter.verses.isEmpty() && textAge(chapter.fetchedAt, now) == TextAge::Expired) {
            chapter.verses.clear();
            deleted = true;
        }
    }
    chapters.removeIf([&now](const auto &it) { return !it->fetchedAt.isValid() || it->fetchedAt.addDays(kRecordDays) <= now; });
    return deleted;
}

const ApiText *findApiText(const QList<ApiText> &texts, const QString &abbrev)
{
    for (const ApiText &t : texts)
        if (t.abbrev.compare(abbrev, Qt::CaseInsensitive) == 0)
            return &t;
    return nullptr;
}

QList<std::pair<QString, int>> chaptersIn(const QList<VerseRange> &ranges)
{
    QList<std::pair<QString, int>> out;
    for (const VerseRange &r : ranges) {
        const ScriptureBook *book = scriptureBookByCode(r.book);
        for (int c = qMax(1, r.startChapter); book && c <= qMin(r.endChapter, book->chapters); ++c)
            if (const std::pair id{r.book, c}; !out.contains(id))
                out << id;
    }
    return out;
}

PassageResult fetchedVerses(const FetchedChapters &chapters, const ApiText &text, const QList<VerseRange> &ranges,
                            const QDateTime &now)
{
    PassageResult result{{text.abbrev, ranges, {}, true}, {}};
    const auto failed = [&result](const QString &error) {
        result.passage.verses.clear();
        result.error = error;
        return result;
    };
    // Check first that every chapter is here. Until then, it's unknown which verses the translation lacks.
    for (const auto &[book, c] : chaptersIn(ranges)) {
        const auto it = chapters.constFind({text.bibleId, book, c});
        if (it == chapters.cend())
            return failed(QStringLiteral("%1 in %2 hasn't been fetched from API.Bible yet.").arg(chapterName(book, c), text.abbrev));
        if (textAge(it->fetchedAt, now) == TextAge::Expired)
            return failed(QStringLiteral("%1 in %2 is over %3 days old, so it has to be fetched again.")
                              .arg(chapterName(book, c), text.abbrev).arg(kTextExpiredDays));
    }
    const auto versesIn = [&](const QString &book, int c) { return chapters.value({text.bibleId, book, c}).verses; };
    const BookSizes sizes{
        [](const QString &book) {
            const ScriptureBook *known = scriptureBookByCode(book);
            return known ? known->chapters : 0;
        },
        [&](const QString &book, int c) {
            int last = 0;
            for (const Verse &v : versesIn(book, c))
                last = qMax(last, v.verseEnd);
            return last;
        }};
    for (const VerseRange &r : ranges) {
        const RangeBounds bounds = resolveRange(r, text.abbrev, sizes);
        if (!bounds.ok())
            return failed(bounds.error);
        for (int c = r.startChapter; c <= r.endChapter; ++c)
            for (const Verse &v : versesIn(r.book, c))
                if ((c > r.startChapter || v.verseEnd >= bounds.startVerse) && (c < r.endChapter || v.verse <= bounds.endVerse))
                    result.passage.verses << v;
    }
    return result;
}

QString apiBiblesPath(const QString &libraryFolder)
{
    return QDir(libraryFolder).filePath(QStringLiteral("api-bibles.sqlite"));
}

ApiBiblesFile readApiBibles(const QString &path)
{
    const QMutexLocker lock(fileMutex());
    ApiBiblesFile out;
    if (!QFileInfo::exists(path))
        return out;
    QSqlError opened;
    // Not read-only: when the power failed during a save, SQLite has to undo it from the journal first.
    const QString error = withConnection(path, QString::fromLatin1(kBusyTimeout), [&](QSqlDatabase &db) {
        QSqlQuery q(db);
        out.state = readVersion(q);
        if (out.state != ApiBiblesFile::State::Ok)
            return QString();
        if (!q.exec(QStringLiteral("SELECT bible_id, book, chapter, fetched_at, absent, verses FROM chapter"))) {
            out.state = q.lastError().nativeErrorCode() == QLatin1String("1") ? ApiBiblesFile::State::Damaged   // no such table
                                                                              : stateFor(q.lastError());
            return QString();
        }
        while (q.next()) {
            const ChapterId id{q.value(0).toString(), q.value(1).toString(), q.value(2).toInt()};
            out.chapters.insert(id, {QDateTime::fromSecsSinceEpoch(q.value(3).toLongLong(), QTimeZone::UTC), q.value(4).toBool(),
                                     versesFrom(q.value(5).toByteArray(), id.book, id.chapter)});
        }
        if (q.lastError().isValid()) {
            out.state = stateFor(q.lastError());
            out.chapters.clear();
        }
        return QString();
    });
    if (!error.isEmpty())
        out.state = ApiBiblesFile::State::Unreadable;
    return out;
}

QString writeApiBibles(const QString &path, const FetchedChapters &chapters, const QDateTime &now)
{
    const QMutexLocker lock(fileMutex());
    constexpr QFile::Permissions onlyThisUser = QFile::ReadOwner | QFile::WriteOwner;
    const auto failed = [](const QString &why) {
        return QStringLiteral("The fetched Bible text couldn't be saved: %1").arg(why);
    };
    FetchedChapters kept = chapters;
    deleteOldText(kept, now);
    if (kept.isEmpty() && !QFileInfo::exists(path))
        return {};
    ApiBiblesFile::State state = ApiBiblesFile::State::Ok;
    const auto write = [&](QSqlDatabase &db) -> QString {
        QSqlQuery q(db);
        state = readVersion(q);
        if (state == ApiBiblesFile::State::TooNew)
            return QStringLiteral("a newer Visualis wrote its file");
        // secure_delete overwrites deleted data with zeros.
        if (state != ApiBiblesFile::State::Ok || !q.exec(QStringLiteral("PRAGMA secure_delete = ON"))
            || !q.exec(QStringLiteral("BEGIN IMMEDIATE")))
            return q.lastError().text();
        q.finish();
        QSqlError refused = replaceChapters(db, kept);
        if (!refused.isValid() && !q.exec(QStringLiteral("COMMIT")))
            refused = q.lastError();
        if (!refused.isValid())
            return {};
        q.exec(QStringLiteral("ROLLBACK"));
        if (saysDamaged(refused))   // past the first page, which has the version
            state = ApiBiblesFile::State::Damaged;
        return refused.text();
    };
    const auto tryIt = [&]() -> QString {
        // Create the file here, because SQLite would let other users read it. Its journal gets the same permissions.
        if (QFile file(path); !file.exists() && !file.open(QIODevice::WriteOnly | QIODevice::NewOnly, onlyThisUser))
            return file.errorString();
        if (!QFile::setPermissions(path, onlyThisUser))
            return QStringLiteral("its file can't be kept private");
        return withConnection(path, QString::fromLatin1(kBusyTimeout), write);
    };
    QString error = tryIt();
    if (state == ApiBiblesFile::State::Damaged) {
        if (!QFile::remove(path))
            return failed(QStringLiteral("its file is damaged and can't be replaced"));
        QFile::remove(path + QStringLiteral("-journal"));
        error = tryIt();
    }
    return error.isEmpty() ? QString() : failed(error);
}

} // namespace visualis

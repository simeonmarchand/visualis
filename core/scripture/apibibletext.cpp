#include "scripture/apibibletext.h"

#include "library/libraryfiles.h"
#include "scripture/biblesource.h"
#include "scripture/books.h"
#include "scripture/bundledsource.h"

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
#include <limits>

namespace visualis {

namespace {

constexpr int kVersion = 1;   // the file's user_version
constexpr int kRecordDays = 90;   // how long it's remembered that a chapter was here once
constexpr char kBusyTimeout[] = "QSQLITE_BUSY_TIMEOUT=1000";   // for another program's lock

// Held while the file is open. On macOS, SQLite gives an I/O error instead of waiting when another thread of this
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

QString replaceChapters(QSqlDatabase &db, const FetchedChapters &chapters)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS chapter (bible_id TEXT NOT NULL, book TEXT NOT NULL, "
                               "chapter INTEGER NOT NULL, fetched_at INTEGER NOT NULL, absent INTEGER NOT NULL, "
                               "verses BLOB, PRIMARY KEY (bible_id, book, chapter))"))
        || !q.exec(QStringLiteral("PRAGMA user_version = %1").arg(kVersion))
        || !q.exec(QStringLiteral("DELETE FROM chapter"))
        || !q.prepare(QStringLiteral("INSERT INTO chapter (bible_id, book, chapter, fetched_at, absent, verses) "
                                     "VALUES (?, ?, ?, ?, ?, ?)")))
        return q.lastError().text();
    for (auto it = chapters.cbegin(); it != chapters.cend(); ++it) {
        const QVariant verses = it->verses.isEmpty() ? QVariant(QMetaType(QMetaType::QByteArray)) : QVariant(toJson(it->verses));
        const QVariantList values{it.key().bibleId, it.key().book, it.key().chapter, it->fetchedAt.toSecsSinceEpoch(),
                                  it->absent ? 1 : 0, verses};
        for (qsizetype i = 0; i < values.size(); ++i)
            q.bindValue(int(i), values[i]);
        if (!q.exec())
            return q.lastError().text();
    }
    return {};
}

} // namespace

TextAge textAge(const QDateTime &fetchedAt, const QDateTime &now)
{
    if (!fetchedAt.isValid() || fetchedAt.addDays(kTextExpiredDays) <= now)
        return TextAge::Expired;
    // A time in the future means that the clock was wrong, so the text may be older than it looks.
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
    // First whether everything is here: until it is, nothing can be said about what the translation lacks.
    for (const auto &[book, c] : chaptersIn(ranges)) {
        const auto it = chapters.constFind({text.bibleId, book, c});
        const QString what = QStringLiteral("%1 in %2").arg(chapterName(book, c), text.abbrev);
        if (it == chapters.cend())
            return failed(missingText(what, TextState::NotFetched));
        if (textAge(it->fetchedAt, now) == TextAge::Expired)
            return failed(missingText(what, TextState::Expired));
    }
    for (const VerseRange &r : ranges) {
        const ScriptureBook *book = scriptureBookByCode(r.book);
        if (!book)
            return failed(QStringLiteral("%1 doesn't have %2.").arg(text.abbrev, r.book));
        for (int c : {r.startChapter, r.endChapter}) {
            if (c < 1 || c > book->chapters)
                return failed(QStringLiteral("%1 has %2 %3 in %4, not %5.")
                                  .arg(QString::fromUtf8(book->name)).arg(book->chapters)
                                  .arg(book->chapters == 1 ? "chapter" : "chapters", text.abbrev).arg(c));
            if (chapters[{text.bibleId, r.book, c}].absent)
                return failed(QStringLiteral("%1 doesn't have %2.").arg(text.abbrev, chapterName(r.book, c)));
        }
        const auto lastVerse = [&](int c) {
            int last = 0;
            for (const Verse &v : chapters[{text.bibleId, r.book, c}].verses)
                last = qMax(last, v.verseEnd);
            return last;
        };
        const auto notThere = [&](int c, int verse) {
            const int last = lastVerse(c);
            return failed(QStringLiteral("%1 has %2 %3 in %4, not %5.")
                              .arg(chapterName(r.book, c)).arg(last).arg(last == 1 ? "verse" : "verses", text.abbrev).arg(verse));
        };
        if (r.startVerse && (*r.startVerse < 1 || *r.startVerse > lastVerse(r.startChapter)))
            return notThere(r.startChapter, *r.startVerse);
        if (r.endVerse && *r.endVerse < 1)
            return notThere(r.endChapter, *r.endVerse);
        // As in BundledSource: a merged verse comes when any verse in it is in range, a psalm title when verse 1 is,
        // and an end verse past the chapter's end stops at its last verse.
        const int startVerse = r.startVerse.value_or(1) == 1 ? 0 : *r.startVerse;
        const int endVerse = r.endVerse.value_or(std::numeric_limits<int>::max());
        for (int c = r.startChapter; c <= r.endChapter; ++c)
            for (const Verse &v : chapters[{text.bibleId, r.book, c}].verses)
                if ((c > r.startChapter || v.verseEnd >= startVerse) && (c < r.endChapter || v.verse <= endVerse))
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
    const QString error = withConnection(path, QStringLiteral("QSQLITE_OPEN_READONLY;") + QLatin1String(kBusyTimeout), [&](QSqlDatabase &db) {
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
        // secure_delete writes zeros over what is deleted.
        if (state != ApiBiblesFile::State::Ok || !q.exec(QStringLiteral("PRAGMA secure_delete = ON"))
            || !q.exec(QStringLiteral("BEGIN IMMEDIATE")))
            return q.lastError().text();
        q.finish();
        const QString refused = replaceChapters(db, kept);
        if (!refused.isEmpty() || !q.exec(QStringLiteral("COMMIT"))) {
            const QString why = refused.isEmpty() ? q.lastError().text() : refused;
            q.exec(QStringLiteral("ROLLBACK"));
            return why;
        }
        return {};
    };
    const auto tryIt = [&]() -> QString {
        // Made here, because SQLite would let other users read it. Its journal gets the same permissions.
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

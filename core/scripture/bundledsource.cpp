#include "scripture/bundledsource.h"

#include "scripture/books.h"

#include <QAtomicInteger>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <limits>

namespace visualis {

Q_LOGGING_CATEGORY(lcBibles, "visualis.bibles")

namespace {

// The spike's schema (spikes/scripture/import_usfx.py), with the attribution split the way the
// translation registry stores it (spec section 2).
const char *const kSchema[] = {
    R"(CREATE TABLE IF NOT EXISTS translation (
        id INTEGER PRIMARY KEY,
        abbrev TEXT NOT NULL UNIQUE,
        name TEXT NOT NULL,
        license_basis TEXT NOT NULL CHECK (license_basis <> ''),
        attribution_short TEXT NOT NULL,
        attribution_full TEXT NOT NULL,
        source TEXT NOT NULL
    ))",
    R"(CREATE TABLE IF NOT EXISTS book (
        translation_id INTEGER NOT NULL REFERENCES translation(id),
        code TEXT NOT NULL,
        ord INTEGER NOT NULL,
        name TEXT NOT NULL,
        PRIMARY KEY (translation_id, code)
    ))",
    R"(CREATE TABLE IF NOT EXISTS verse (
        translation_id INTEGER NOT NULL REFERENCES translation(id),
        book TEXT NOT NULL,
        chapter INTEGER NOT NULL,
        verse INTEGER NOT NULL,
        verse_end INTEGER NOT NULL,
        paragraph INTEGER NOT NULL,
        text TEXT NOT NULL,
        markup TEXT NOT NULL,
        PRIMARY KEY (translation_id, book, chapter, verse)
    ) WITHOUT ROWID)",
    // Full-text find (#238). `verse` has no rowid for an external-content index to point at,
    // so the index keeps its own copy of the text. Rowids: see translationRows().
    R"(CREATE VIRTUAL TABLE IF NOT EXISTS verse_text USING fts5(
        text, book UNINDEXED, chapter UNINDEXED, verse UNINDEXED,
        tokenize = 'unicode61 remove_diacritics 2'
    ))",
};

// A translation's rows in verse_text: a block of rowids of its own, in Bible order. FTS5 limits
// a search to a rowid range from its index alone; a column filter would read every match's
// stored row, which made a common word ten times slower (docs/benchmarks/2026-12-08-bible-full-text.md).
std::pair<qint64, qint64> translationRows(qint64 translationId)
{
    return {translationId << 32, (translationId + 1) << 32};
}

QString bookName(const QString &code)
{
    const ScriptureBook *book = scriptureBookByCode(code);
    return book ? QString::fromUtf8(book->name) : code;
}

QString plural(int n, const char *word)
{
    return QStringLiteral("%1 %2%3").arg(n).arg(QLatin1String(word)).arg(n == 1 ? "" : "s");
}

// A verse from a query that selected book, chapter, verse, verse_end, paragraph, text and
// markup first, in that order.
Verse verseFrom(const QSqlQuery &q)
{
    Verse v;
    v.book = q.value(0).toString();
    v.chapter = q.value(1).toInt();
    v.verse = q.value(2).toInt();
    v.verseEnd = q.value(3).toInt();
    v.paragraph = q.value(4).toBool();
    v.text = q.value(5).toString();
    v.markup = q.value(6).toString();
    v.missing = v.verse > 0 && v.text.isEmpty();
    return v;
}

// A null QString binds as SQL NULL; the columns hold empty text instead.
QString notNull(const QString &s)
{
    return s.isNull() ? QStringLiteral("") : s;
}

QString removeOne(QSqlDatabase &db, qint64 id)
{
    QSqlQuery q(db);
    for (const char *table : {"verse", "book"}) {
        q.prepare(QStringLiteral("DELETE FROM %1 WHERE translation_id = ?").arg(QLatin1String(table)));
        q.addBindValue(id);
        if (!q.exec())
            return q.lastError().text();
    }
    const auto [first, end] = translationRows(id);
    q.prepare(QStringLiteral("DELETE FROM verse_text WHERE rowid >= ? AND rowid < ?"));
    q.addBindValue(first);
    q.addBindValue(end);
    if (!q.exec())
        return q.lastError().text();
    q.prepare(QStringLiteral("DELETE FROM translation WHERE id = ?"));
    q.addBindValue(id);
    return q.exec() ? QString() : q.lastError().text();
}

QString removeAll(QSqlDatabase &db, const QString &abbrev)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT id, abbrev FROM translation")))
        return q.lastError().text();
    QList<qint64> ids;
    while (q.next())   // compared here, because SQLite's NOCASE ignores the case of ASCII letters only
        if (q.value(1).toString().compare(abbrev, Qt::CaseInsensitive) == 0)
            ids << q.value(0).toLongLong();
    if (q.lastError().isValid())
        return q.lastError().text();
    for (qint64 id : std::as_const(ids))
        if (const QString error = removeOne(db, id); !error.isEmpty())
            return error;
    return {};
}

QString writeAll(QSqlDatabase &db, const BundledTranslation &t, const UsfxImport &imported, const std::atomic_bool *stop)
{
    const auto stopped = [stop] { return stop && *stop; };
    QSqlQuery q(db);
    for (const char *statement : kSchema)
        if (!q.exec(QString::fromLatin1(statement)))
            return q.lastError().text();
    if (const QString error = removeAll(db, t.abbrev); !error.isEmpty())
        return error;

    q.prepare(QStringLiteral("INSERT INTO translation (abbrev, name, license_basis, attribution_short, "
                             "attribution_full, source) VALUES (?, ?, ?, ?, ?, ?)"));
    for (const QString &value : {t.abbrev, t.name, t.licenseBasis, t.attributionShort, t.attributionFull, t.source})
        q.addBindValue(notNull(value));
    if (!q.exec())
        return q.lastError().text();
    const QVariant id = q.lastInsertId();

    QStringList books;
    for (const UsfxVerse &v : imported.verses)
        if (!books.contains(v.book))
            books << v.book;
    q.prepare(QStringLiteral("INSERT INTO book (translation_id, code, ord, name) VALUES (?, ?, ?, ?)"));
    for (qsizetype i = 0; i < books.size(); ++i) {
        q.addBindValue(id);
        q.addBindValue(books[i]);
        q.addBindValue(int(i + 1));
        q.addBindValue(bookName(books[i]));
        if (!q.exec())
            return q.lastError().text();
    }

    q.prepare(QStringLiteral("INSERT INTO verse (translation_id, book, chapter, verse, verse_end, paragraph, text, "
                             "markup) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"));
    for (const UsfxVerse &v : imported.verses) {
        if (stopped())
            return QStringLiteral("stopped");
        q.addBindValue(id);
        q.addBindValue(v.book);
        q.addBindValue(v.chapter);
        q.addBindValue(v.verse);
        q.addBindValue(v.verseEnd);
        q.addBindValue(v.paragraph ? 1 : 0);
        q.addBindValue(notNull(v.text));
        q.addBindValue(notNull(v.markup));
        if (!q.exec())
            return QStringLiteral("%1 %2:%3: %4").arg(v.book).arg(v.chapter).arg(v.verse).arg(q.lastError().text());
    }

    q.prepare(QStringLiteral("INSERT INTO verse_text (rowid, text, book, chapter, verse) VALUES (?, ?, ?, ?, ?)"));
    qint64 row = translationRows(id.toLongLong()).first;
    for (const UsfxVerse &v : imported.verses) {
        // A psalm title isn't a reading to add, and a left-out verse has no words.
        if (v.verse == 0 || v.text.isEmpty())
            continue;
        if (stopped())
            return QStringLiteral("stopped");
        q.addBindValue(row++);
        q.addBindValue(v.text);
        q.addBindValue(v.book);
        q.addBindValue(v.chapter);
        q.addBindValue(v.verse);
        if (!q.exec())
            return QStringLiteral("%1 %2:%3: %4").arg(v.book).arg(v.chapter).arg(v.verse).arg(q.lastError().text());
    }
    return {};
}

// Runs all of `change` or none of it.
template <typename Change>
QString inTransaction(QSqlDatabase &db, Change change)
{
    if (!db.transaction())
        return db.lastError().text();
    const QString error = change();
    if (!error.isEmpty()) {
        db.rollback();
        return error;
    }
    return db.commit() ? QString() : db.lastError().text();
}

} // namespace

QString writeBundledTranslation(QSqlDatabase db, const BundledTranslation &translation, const UsfxImport &imported,
                                const std::atomic_bool *stop)
{
    if (translation.licenseBasis.isEmpty())   // plan 7.1: no text without a recorded basis
        return QStringLiteral("%1 has no license basis; it can't be bundled.").arg(translation.abbrev);
    if (!imported.ok())
        return imported.error;
    return inTransaction(db, [&] { return writeAll(db, translation, imported, stop); });
}

QString removeBundledTranslation(QSqlDatabase db, const QString &abbrev)
{
    return inTransaction(db, [&] { return removeAll(db, abbrev); });
}

bool saysDamaged(const QSqlError &error)
{
    const int code = error.nativeErrorCode().toInt() & 0xff;
    return code == 11 || code == 26;   // SQLITE_CORRUPT, SQLITE_NOTADB
}

bool saysLocked(const QSqlError &error)
{
    const int code = error.nativeErrorCode().toInt() & 0xff;
    return code == 5 || code == 6;   // SQLITE_BUSY, SQLITE_LOCKED
}

BundledSource::BundledSource(const QString &path)
{
    static QAtomicInteger<int> next = 0;
    m_connectionName = QStringLiteral("visualis-bibles-%1").arg(next.fetchAndAddRelaxed(1));
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    if (!QFileInfo(path).isFile()) {
        m_openError = QStringLiteral("The bundled Bibles are missing (%1).").arg(path);
        return;
    }
    db.setDatabaseName(path);
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=0"));
    QSqlQuery q(db);
    if (!db.open() || !(q = QSqlQuery(db)).exec(QStringLiteral("PRAGMA user_version")) || !q.next()) {
        const QSqlError error = db.isOpen() ? q.lastError() : db.lastError();
        m_damaged = saysDamaged(error);
        m_openError = QStringLiteral("Can't open the Bibles in %1: %2").arg(path, error.text());
        return;
    }
    m_fileVersion = q.value(0).toInt();
    if (!q.exec(QStringLiteral("SELECT id, abbrev FROM translation LIMIT 0"))
        || !q.exec(QStringLiteral("SELECT verse_end, markup FROM verse LIMIT 0"))) {
        m_damaged = saysDamaged(q.lastError()) || q.lastError().nativeErrorCode() == QLatin1String("1");   // no such table
        m_openError = QStringLiteral("%1 isn't a Bibles database: %2").arg(path, q.lastError().text());
    }
    // A bibles.sqlite from before #238 has no index. Not the operator's problem: verses still
    // read, and search just has no verses to offer.
    else if (!q.exec(QStringLiteral("SELECT rowid FROM verse_text LIMIT 0")))
        qCWarning(lcBibles).noquote() << "can't search the Bibles in" << path << ":" << q.lastError().text();
    else
        m_canFind = true;
}

bool BundledSource::run(QSqlQuery &q, const QString &sql, const QVariantList &values) const
{
    bool ok = q.prepare(sql);
    if (ok) {
        for (const QVariant &value : values)
            q.addBindValue(value);
        ok = q.exec();
    }
    if (!ok)
        m_lastError = q.lastError();
    return ok;
}

bool BundledSource::next(QSqlQuery &q) const
{
    if (q.next())
        return true;
    if (q.lastError().isValid())
        m_lastError = q.lastError();
    return false;
}

std::optional<qint64> BundledSource::translationId(const QString &abbrev) const
{
    QSqlQuery q(database());
    if (!run(q, QStringLiteral("SELECT id FROM translation WHERE abbrev = ?"), {abbrev}) || !next(q))
        return std::nullopt;
    return q.value(0).toLongLong();
}

BundledSource::~BundledSource()
{
    database().close();
    QSqlDatabase::removeDatabase(m_connectionName);
}

QSqlDatabase BundledSource::database() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

QList<BundledTranslation> BundledSource::translations() const
{
    m_lastError = {};
    if (!m_openError.isEmpty())
        return {};
    QSqlQuery q(database());
    QList<BundledTranslation> out;
    if (!run(q, QStringLiteral("SELECT abbrev, name, license_basis, attribution_short, attribution_full, source "
                               "FROM translation ORDER BY id")))
        return out;
    while (next(q))
        out << BundledTranslation{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(),
                                  q.value(3).toString(), q.value(4).toString(), q.value(5).toString()};
    return out;
}

QString BundledSource::countingTranslation() const
{
    const QList<BundledTranslation> bundled = translations();
    for (const BundledTranslation &t : bundled)
        if (t.abbrev == QLatin1String("KJV"))
            return t.abbrev;
    return bundled.isEmpty() ? QString() : bundled.first().abbrev;
}

PassageResult BundledSource::verses(const QString &translation, const QList<VerseRange> &ranges)
{
    m_lastError = {};
    PassageResult result = lookUp(translation, ranges);
    if (m_lastError.isValid()) {   // a query that failed says nothing about what the translation has
        result.passage.verses.clear();
        result.error = QStringLiteral("Couldn't read %1 in %2: %3")
                           .arg(formatReference(ranges), translation, m_lastError.text());
    }
    return result;
}

PassageResult BundledSource::lookUp(const QString &translation, const QList<VerseRange> &ranges) const
{
    PassageResult result;
    result.passage.translation = translation;
    result.passage.ranges = ranges;
    const auto failed = [&result](const QString &error) {
        result.passage.verses.clear();
        result.error = error;
        return result;
    };
    if (!m_openError.isEmpty())
        return failed(m_openError);

    const std::optional<qint64> translationRow = translationId(translation);
    if (!translationRow)
        return failed(QStringLiteral("There's no bundled translation '%1'.").arg(translation));
    const QVariant id = *translationRow;
    QSqlQuery q(database());

    // The largest value in a chapter or book, or 0 when it has no verses.
    const auto largest = [&](const char *sql, const QString &book, std::optional<int> chapter) {
        QSqlQuery m(database());
        QVariantList values{id, book};
        if (chapter)
            values << *chapter;
        return run(m, QString::fromLatin1(sql), values) && next(m) ? m.value(0).toInt() : 0;
    };

    for (const VerseRange &r : ranges) {
        const QString name = bookName(r.book);
        const int lastChapter = largest("SELECT max(chapter) FROM verse WHERE translation_id = ? AND book = ?", r.book, {});
        if (lastChapter == 0)
            return failed(QStringLiteral("%1 doesn't have %2.").arg(translation, name));
        for (int c : {r.startChapter, r.endChapter})
            if (c < 1 || c > lastChapter)
                return failed(QStringLiteral("%1 has %2 in %3, not %4.")
                                  .arg(name, plural(lastChapter, "chapter"), translation).arg(c));
        const auto lastVerseIn = [&](int chapter) {
            return largest("SELECT max(verse_end) FROM verse WHERE translation_id = ? AND book = ? "
                           "AND chapter = ? AND verse > 0", r.book, chapter);
        };
        const auto chapterName = [&](int chapter) {
            return formatReference({VerseRange{r.book, chapter, {}, chapter, {}}});
        };
        const auto notThere = [&](int chapter, int last, int verse) {
            return failed(QStringLiteral("%1 has %2 in %3, not %4.")
                              .arg(chapterName(chapter), plural(last, "verse"), translation).arg(verse));
        };
        const int startLast = lastVerseIn(r.startChapter);
        const int endLast = r.endChapter == r.startChapter ? startLast : lastVerseIn(r.endChapter);
        for (const auto &[chapter, last] : {std::pair{r.startChapter, startLast}, std::pair{r.endChapter, endLast}})
            if (last == 0)
                return failed(QStringLiteral("%1 doesn't have %2.").arg(translation, chapterName(chapter)));
        if (r.startVerse && (*r.startVerse < 1 || *r.startVerse > startLast))
            return notThere(r.startChapter, startLast, *r.startVerse);
        // An end verse past the chapter's last verse stops at the last verse (#340). The query
        // below returns nothing past it.
        if (r.endVerse && *r.endVerse < 1)
            return notThere(r.endChapter, endLast, *r.endVerse);

        // A merged verse comes when any verse in it is in range; a psalm title (verse 0) when
        // verse 1 of its chapter is.
        const int startVerse = r.startVerse.value_or(1) == 1 ? 0 : *r.startVerse;
        const int endVerse = r.endVerse.value_or(std::numeric_limits<int>::max());
        if (!run(q, QStringLiteral(
                        "SELECT book, chapter, verse, verse_end, paragraph, text, markup FROM verse "
                        "WHERE translation_id = ? AND book = ? "
                        "AND (chapter > ? OR (chapter = ? AND verse_end >= ?)) "
                        "AND (chapter < ? OR (chapter = ? AND verse <= ?)) "
                        "ORDER BY chapter, verse"),
                 {id, r.book, r.startChapter, r.startChapter, startVerse, r.endChapter, r.endChapter, endVerse}))
            return result;   // verses() says why
        while (next(q))
            result.passage.verses << verseFrom(q);
    }
    return result;
}

VerseMatches BundledSource::findVerses(const QString &translation, const QString &text, int limit) const
{
    m_lastError = {};
    VerseMatches matches;
    if (!m_canFind || limit < 1)
        return matches;
    // Each word as an FTS5 string, so the operator's quotes and operators are only words. NFC
    // first: a combining accent would otherwise split a word in two.
    static const QRegularExpression notWordChars(QStringLiteral("[^\\p{L}\\p{N}]+"));
    QStringList terms;
    for (const QString &word : text.normalized(QString::NormalizationForm_C).split(notWordChars, Qt::SkipEmptyParts))
        terms << QLatin1Char('"') + word + QLatin1Char('"');
    if (terms.isEmpty())
        return matches;
    // The word being typed; a space or punctuation after it says it's finished.
    if (const QChar last = text.back(); last.isLetterOrNumber() || last.isMark())
        terms.last() += QLatin1Char('*');
    const auto failed = [&] {
        qCWarning(lcBibles).noquote() << "couldn't search" << translation << "for" << text << ":" << m_lastError.text();
        return VerseMatches();
    };
    const std::optional<qint64> id = translationId(translation);
    if (!id)
        return m_lastError.isValid() ? failed() : matches;
    const auto [first, end] = translationRows(*id);
    const QString everyWord = terms.join(u' ');

    // Counted apart: a count(*) OVER () in the query below reads every match's stored row, which
    // took a common word from 47 to 84 ms (docs/benchmarks/2026-12-08-bible-full-text.md).
    QSqlQuery q(database());
    if (!run(q, QStringLiteral("SELECT count(*) FROM verse_text WHERE verse_text MATCH ? AND rowid >= ? AND rowid < ?"),
             {everyWord, first, end})
        || !next(q))
        return failed();
    matches.total = q.value(0).toInt();

    // The words as a phrase first, a remembered line, then the same words anywhere in a verse;
    // each in Bible order.
    const QString versesSql = QStringLiteral(
        "SELECT v.book, v.chapter, v.verse, v.verse_end, v.paragraph, v.text, v.markup FROM ("
        "  SELECT rowid AS row, book, chapter, verse,"
        "    rowid IN (SELECT rowid FROM verse_text WHERE verse_text MATCH ? AND rowid >= ? AND rowid < ?) AS phrase"
        "  FROM verse_text WHERE verse_text MATCH ? AND rowid >= ? AND rowid < ?"
        "  ORDER BY phrase DESC, row LIMIT ?) f "
        "JOIN verse v ON v.translation_id = ? AND v.book = f.book AND v.chapter = f.chapter AND v.verse = f.verse "
        "ORDER BY f.phrase DESC, f.row");
    if (!run(q, versesSql, {terms.join(QStringLiteral(" + ")), first, end, everyWord, first, end, limit, *id}))
        return failed();
    while (next(q))
        matches.verses << verseFrom(q);
    return m_lastError.isValid() ? failed() : matches;
}

} // namespace visualis

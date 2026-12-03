#include "scripture/reference.h"

#include "scripture/books.h"

#include <QList>
#include <QRegularExpression>

#include <climits>

namespace visualis {

namespace {

int letters(const QString &folded)
{
    int n = 0;
    for (QChar c : folded)
        n += c.isLetter();
    return n;
}

} // namespace

std::optional<ScriptureMention> findScriptureReference(const QString &text)
{
    // Chapter, optional :verse (or .verse), an optional range, then more parts after a comma
    // or semicolon: "3:16", "13:4-7", "3:16-4:2", "3:16, 18", "1:1-5; 2:1".
    static const QString dash = QStringLiteral("[-\\x{2010}-\\x{2015}\\x{2212}]");
    static const QString range = QStringLiteral("(?:\\s*%1\\s*(?:\\d+\\s*[:.]\\s*)?\\d+[a-z]?)?").arg(dash);
    static const QRegularExpression spec(
        QStringLiteral("(?<![\\p{L}\\d])(\\d+)(?:\\s*[:.]\\s*(\\d+)[a-z]?)?%1"
                       "(?:\\s*[,;]\\s*\\d+(?:\\s*[:.]\\s*\\d+)?[a-z]?%1)*(?![\\p{L}\\d])").arg(range),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\d]+"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression clock(QStringLiteral("^\\s*[ap]\\.?m\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression trailing(QStringLiteral("[\\s.!]*$"));

    const qsizetype first = text.indexOf(QRegularExpression(QStringLiteral("\\S")));
    const qsizetype last = text.indexOf(trailing);   // where trailing spaces and stops begin

    for (auto specs = spec.globalMatch(text); specs.hasNext();) {
        const QRegularExpressionMatch m = specs.next();
        const qsizetype at = m.capturedStart();
        // The book is the last one to four words before the numbers, longest first.
        QList<qsizetype> starts;
        for (auto words = word.globalMatch(text.left(at)); words.hasNext();)
            starts << words.next().capturedStart();
        for (qsizetype k = qMin<qsizetype>(4, starts.size()); k >= 1; --k) {
            const qsizetype from = starts[starts.size() - k];
            const QString key = foldBookName(text.mid(from, at - from));
            const ScriptureBook *book = scriptureBookByFoldedName(key);
            if (!book)
                continue;
            const bool whole = from == first && m.capturedEnd() >= last;
            const bool hasVerse = m.hasCaptured(2);
            // "John 99:1" isn't a reference. In a one-chapter book a lone number is a verse ("Jude 3").
            const int chapter = m.captured(1).toInt();
            const bool verseOnly = book->chapters == 1 && !hasVerse;
            if (chapter < 1 || (!verseOnly && chapter > book->chapters))
                break;   // not a shorter name either: "1 John 6:1" must not become "John 6:1"
            if (!whole) {
                const QString bare = QString(key).remove(QRegularExpression(QStringLiteral("^[123] ")));
                if (!hasVerse || letters(bare) < 3 || clock.match(text.mid(m.capturedEnd())).hasMatch())
                    break;
            }
            return ScriptureMention{text.mid(from, m.capturedEnd() - from).trimmed(), QString::fromLatin1(book->name),
                                    int(from)};
        }
    }
    return std::nullopt;
}

namespace {

QString bookName(const QString &code)
{
    const ScriptureBook *book = scriptureBookByCode(code);
    return book ? QString::fromLatin1(book->name) : code;
}

bool oneChapter(const QString &code)
{
    const ScriptureBook *book = scriptureBookByCode(code);
    return book && book->chapters == 1;
}

// A name, code or alias, else a unique prefix of a full name: "Phili" is Philippians, but
// "Ju" could be Judges or Jude. Null, with `error` set, when it isn't one book.
const ScriptureBook *findBook(const QString &name, QString *error = nullptr)
{
    const QString key = foldBookName(name);
    if (const ScriptureBook *book = scriptureBookByFoldedName(key))
        return book;
    QList<const ScriptureBook *> hits;
    if (QString(key).remove(QLatin1Char(' ')).size() >= 2)
        for (const ScriptureBook &book : scriptureBooks())
            if (foldBookName(QString::fromLatin1(book.name)).startsWith(key))
                hits << &book;
    if (hits.size() == 1)
        return hits.first();
    if (error) {
        QStringList names;
        for (const ScriptureBook *book : hits)
            names << QString::fromLatin1(book->name);
        *error = hits.isEmpty() ? QStringLiteral("unknown book '%1'").arg(name.trimmed())
                                : QStringLiteral("'%1' could be %2").arg(name.trimmed(), names.join(QStringLiteral(" or ")));
    }
    return nullptr;
}

QString normalized(const QString &text)
{
    static const QRegularExpression dash(QStringLiteral("[\\x{2010}-\\x{2015}\\x{2212}]"));
    static const QRegularExpression to(QStringLiteral("\\s+(?:to|through|thru)\\s+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression verses(QStringLiteral("\\b(?:verses?|vv?)\\b\\.?"), QRegularExpression::CaseInsensitiveOption);
    return QString(text).replace(dash, QStringLiteral("-")).replace(to, QStringLiteral("-")).replace(verses, QStringLiteral(" "));
}

std::optional<int> number(const QRegularExpressionMatch &m, const char *group)
{
    const QString n = m.captured(QLatin1String(group));
    return n.isEmpty() ? std::nullopt : std::optional<int>(n.toInt());
}

} // namespace

ParsedReference parseReference(const QString &text)
{
    static const QString bookPattern =
        QStringLiteral("(?<book>(?:[123]|iii|ii|i|first|second|third|1st|2nd|3rd)?\\s*[a-z][a-z .]*?)");
    static const QString spec = QStringLiteral("(?<c1>\\d+)[a-z]?(?:\\s*[:.]\\s*(?<v1>\\d+)[a-z]?)?"
                                               "(?:\\s*-\\s*(?:(?<c2>\\d+)\\s*[:.]\\s*)?(?<n2>\\d+)[a-z]?)?");
    static const QRegularExpression partPattern(
        QStringLiteral("^\\s*(?:%1\\s*(?=\\d))?%2\\s*$").arg(bookPattern, spec), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression wholeBookPattern(QStringLiteral("^\\s*%1\\s*$").arg(bookPattern),
                                                     QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression separator(QStringLiteral("[;,]"));

    const auto fail = [](const QString &message) { return ParsedReference{{}, message}; };
    QList<VerseRange> ranges;
    QString book;
    int chapter = 0;          // the current chapter, for bare verses after a comma
    bool verseMode = false;   // whether the part before named verses
    const QString s = normalized(text);
    QChar sep = QLatin1Char(';');
    qsizetype from = 0;
    while (from <= s.size()) {
        qsizetype to = s.indexOf(separator, from);
        if (to < 0)
            to = s.size();
        const QString part = s.mid(from, to - from).trimmed();
        if (part.isEmpty())
            return fail(QStringLiteral("empty part in '%1'").arg(text.trimmed()));

        const QRegularExpressionMatch m = partPattern.match(part);
        if (!m.hasMatch()) {
            const QRegularExpressionMatch whole = wholeBookPattern.match(part);
            if (!whole.hasMatch())
                return fail(QStringLiteral("can't read '%1'").arg(part));
            // "Philemon", "Jude": a whole book only makes sense for a one-chapter book.
            const QString name = whole.captured(QStringLiteral("book"));
            QString error;
            const ScriptureBook *found = findBook(name, &error);
            if (!found) {
                const QStringList words = name.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (qsizetype n = 1; n < words.size(); ++n)
                    if (findBook(words.first(n).join(QLatin1Char(' '))))
                        return fail(QStringLiteral("can't read '%1'").arg(part));   // "John three"
                return fail(error);
            }
            if (found->chapters != 1)
                return fail(QStringLiteral("'%1' needs a chapter").arg(part));
            book = QString::fromLatin1(found->code);
            chapter = 1;
            verseMode = false;
            ranges << VerseRange{book, 1, std::nullopt, 1, std::nullopt};
        } else {
            const bool named = m.hasCaptured(QStringLiteral("book"));
            if (named) {
                QString error;
                const ScriptureBook *found = findBook(m.captured(QStringLiteral("book")), &error);
                if (!found)
                    return fail(error);
                book = QString::fromLatin1(found->code);
                chapter = 0;
                verseMode = false;
            } else if (book.isEmpty()) {
                return fail(QStringLiteral("'%1' needs a book name").arg(part));
            }

            const int c1 = m.captured(QStringLiteral("c1")).toInt();
            const std::optional<int> v1 = number(m, "v1"), c2 = number(m, "c2"), n2 = number(m, "n2");
            const bool bareVerse = !named && !v1 && sep == QLatin1Char(',') && verseMode;

            VerseRange r;
            if (oneChapter(book) && !v1 && !bareVerse) {
                if (c2)
                    return fail(QStringLiteral("%1 has one chapter").arg(bookName(book)));
                if (c1 == 1 && !n2) {   // "Jude 1": the whole book
                    r = {book, 1, std::nullopt, 1, std::nullopt};
                    verseMode = false;
                } else {                // "Jude 3", "Jude 3-5"
                    r = {book, 1, c1, 1, n2.value_or(c1)};
                    verseMode = true;
                }
            } else if (bareVerse) {     // "John 3:16, 18-20"
                r = c2 ? VerseRange{book, chapter, c1, *c2, n2} : VerseRange{book, chapter, c1, chapter, n2.value_or(c1)};
            } else if (!v1) {           // chapters: "Ps 23", "Gen 1-2"
                if (c2)
                    return fail(QStringLiteral("can't read '%1'").arg(part));
                r = {book, c1, std::nullopt, n2.value_or(c1), std::nullopt};
                verseMode = false;
            } else {                    // "John 3:16", "3:16-18", "3:16-4:2"
                r = {book, c1, v1, c2.value_or(c1), n2 ? n2 : v1};
                verseMode = true;
            }
            if (std::pair(r.endChapter, r.endVerse.value_or(INT_MAX)) < std::pair(r.startChapter, r.startVerse.value_or(0)))
                return fail(QStringLiteral("'%1' ends before it starts").arg(part));
            chapter = r.endChapter;
            ranges << r;
        }
        if (to < s.size())
            sep = s.at(to);
        from = to + 1;
    }
    return {ranges, {}};
}

namespace {

const QString dash = QStringLiteral("\u2013");

QString versesText(const VerseRange &r)
{
    return QString::number(*r.startVerse) + (r.endVerse != r.startVerse ? dash + QString::number(*r.endVerse) : QString());
}

// The range without its book: "8:28–39", "23", "3:16–4:2", or "3–5" in a one-chapter book.
QString rangeText(const VerseRange &r)
{
    if (oneChapter(r.book))
        return r.startVerse ? versesText(r) : QString();
    if (!r.startVerse && !r.endVerse)
        return QString::number(r.startChapter) + (r.endChapter != r.startChapter ? dash + QString::number(r.endChapter) : QString());
    const QString start = QStringLiteral("%1:%2").arg(r.startChapter).arg(r.startVerse.value_or(1));
    if (r.endChapter == r.startChapter)
        return start + (r.endVerse && r.endVerse != r.startVerse ? dash + QString::number(*r.endVerse) : QString());
    return start + dash + QString::number(r.endChapter) + (r.endVerse ? QStringLiteral(":%1").arg(*r.endVerse) : QString());
}

} // namespace

QString formatReference(const QList<VerseRange> &ranges)
{
    QString out;
    const VerseRange *previous = nullptr;
    for (const VerseRange &r : ranges) {
        const QString text = rangeText(r);
        if (previous && previous->book == r.book && !text.isEmpty()) {
            // Read back by parseReference: after a comma a bare number is a verse in the chapter before.
            const bool sameChapter = previous->endVerse && r.startVerse && r.endVerse
                                     && r.startChapter == previous->endChapter && r.endChapter == r.startChapter;
            out += sameChapter ? QStringLiteral(", ") + versesText(r) : QStringLiteral("; ") + text;
        } else {
            QString name = bookName(r.book);
            if (r.book == QLatin1String("PSA") && r.startChapter == r.endChapter)
                name = QStringLiteral("Psalm");   // "Psalm 23", "Psalms 1–2"
            if (previous)
                out += QStringLiteral("; ");
            out += text.isEmpty() ? name : name + QLatin1Char(' ') + text;
        }
        previous = &r;
    }
    return out;
}

} // namespace visualis

#include "scripture/reference.h"

#include "scripture/books.h"

#include <QList>
#include <QRegularExpression>

#include <algorithm>
#include <climits>
#include <utility>

namespace visualis {

namespace {

int letters(const QString &folded)
{
    int n = 0;
    for (QChar c : folded)
        n += c.isLetter();
    return n;
}

const QString enDash = QStringLiteral("–");

QString unknownBookError(const QString &name, const BookMatch &match)
{
    if (match.candidates.isEmpty())
        return QStringLiteral("unknown book '%1'").arg(name.trimmed());
    QStringList names;
    for (const ScriptureBook *book : match.candidates)
        names << QString::fromLatin1(book->name);
    return QStringLiteral("'%1' could be %2").arg(name.trimmed(), names.join(QStringLiteral(" or ")));
}

QString normalized(const QString &text)
{
    static const QRegularExpression dash(QStringLiteral("[\\x{2010}-\\x{2015}\\x{2212}]"));
    static const QRegularExpression to(QStringLiteral("\\s+(?:to|through|thru)\\s+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression verses(QStringLiteral("\\b(?:verses?|vv?)\\b\\.?"), QRegularExpression::CaseInsensitiveOption);
    // Pasted titles bring non-breaking and other Unicode spaces; the patterns below match ASCII ones.
    static const QRegularExpression space(QStringLiteral("\\s"), QRegularExpression::UseUnicodePropertiesOption);
    return QString(text).replace(space, QStringLiteral(" ")).replace(dash, QStringLiteral("-")).replace(to, QStringLiteral("-")).replace(verses, QStringLiteral(" "));
}

std::optional<int> number(const QRegularExpressionMatch &m, const char *group)
{
    const QString n = m.captured(QLatin1String(group));
    return n.isEmpty() ? std::nullopt : std::optional<int>(n.toInt());
}

// "3" or "3–5".
QString span(int first, int last)
{
    return first == last ? QString::number(first) : QString::number(first) + enDash + QString::number(last);
}

bool oneChapter(const VerseRange &r)
{
    const ScriptureBook *book = scriptureBookByCode(r.book);
    return book && book->chapters == 1;
}

// The range without its book: "8:28–39", "23", "3:16–4:2", or "3–5" in a one-chapter book.
QString rangeText(const VerseRange &r)
{
    Q_ASSERT(r.startVerse.has_value() == r.endVerse.has_value());
    if (!r.startVerse || !r.endVerse)
        return oneChapter(r) ? QString() : span(r.startChapter, r.endChapter);
    if (oneChapter(r))
        return span(*r.startVerse, *r.endVerse);
    if (r.startChapter == r.endChapter)
        return QStringLiteral("%1:%2").arg(r.startChapter).arg(span(*r.startVerse, *r.endVerse));
    return QStringLiteral("%1:%2%3%4:%5").arg(r.startChapter).arg(*r.startVerse).arg(enDash).arg(r.endChapter).arg(*r.endVerse);
}

// `r` is written after `previous` without naming its book again. A whole one-chapter book has
// no range text, so its text names the book.
bool continuesBook(const VerseRange &previous, const VerseRange &r)
{
    return previous.book == r.book && (r.startVerse || !oneChapter(r));
}

// A verse's place as (chapter, verse). A whole chapter runs from verse 1 to INT_MAX, because
// where a chapter ends depends on the translation.
using VersePos = std::pair<int, int>;

VersePos firstVerse(const VerseRange &r)
{
    return {r.startChapter, r.startVerse.value_or(1)};
}

VersePos lastVerse(const VerseRange &r)
{
    return {r.endChapter, r.endVerse.value_or(INT_MAX)};
}

// The place right after `p`. After a whole chapter comes the next chapter.
VersePos following(VersePos p)
{
    return p.second == INT_MAX ? VersePos(p.first + 1, 1) : VersePos(p.first, p.second + 1);
}

struct Span {
    QString book;
    VersePos first;
    VersePos last;

    bool operator==(const Span &) const = default;
};

// Joins each range to the one before it when it overlaps or directly follows it, so
// "John 3:16, 17" becomes "John 3:16–17". Keeps the written order, because slides show verses
// in that order.
QList<Span> joinedSpans(const QList<VerseRange> &ranges)
{
    QList<Span> spans;
    for (const VerseRange &r : ranges) {
        const Span s{r.book, firstVerse(r), lastVerse(r)};
        if (!spans.isEmpty()) {
            Span &previous = spans.last();
            if (s.book == previous.book && s.first >= previous.first && s.first <= following(previous.last)) {
                previous.last = std::max(previous.last, s.last);
                continue;
            }
        }
        spans << s;
    }
    return spans;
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
            const ScriptureBook *book = scriptureBookByName(key);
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

ParsedReference parseReference(const QString &text)
{
    static const QString bookPattern = QStringLiteral("(?<book>[123]?\\s*[a-z][a-z .]*?)");
    static const QString spec = QStringLiteral("(?<c1>\\d{1,3})[a-z]?(?:\\s*[:.]\\s*(?<v1>\\d{1,3})[a-z]?)?"
                                               "(?:\\s*-\\s*(?:(?<c2>\\d{1,3})\\s*[:.]\\s*)?(?<n2>\\d{1,3})[a-z]?)?");
    static const QRegularExpression partPattern(
        QStringLiteral("^\\s*(?:%1\\s*(?=\\d))?%2\\s*$").arg(bookPattern, spec), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression wholeBookPattern(QStringLiteral("^\\s*%1\\s*$").arg(bookPattern),
                                                     QRegularExpression::CaseInsensitiveOption);
    // Each part with the separator before it; the first counts as after a semicolon.
    static const QRegularExpression piece(QStringLiteral("(^|[;,])([^;,]*)"));

    const auto fail = [](const QString &message) { return ParsedReference{{}, message}; };
    QList<VerseRange> ranges;
    const ScriptureBook *book = nullptr;   // the last book named, for parts that name none
    bool wholeFromOne = false;             // the last range is a one-chapter book read from "1"
    for (auto pieces = piece.globalMatch(normalized(text)); pieces.hasNext();) {
        const QRegularExpressionMatch p = pieces.next();
        const bool afterComma = p.captured(1) == QLatin1String(",");
        const QString part = p.captured(2).trimmed();
        if (part.isEmpty())
            return fail(QStringLiteral("empty part in '%1'").arg(text.trimmed()));

        const QRegularExpressionMatch m = partPattern.match(part);
        if (!m.hasMatch()) {
            const QRegularExpressionMatch whole = wholeBookPattern.match(part);
            if (!whole.hasMatch())
                return fail(QStringLiteral("can't read '%1'").arg(part));
            // "Philemon", "Jude": a whole book only makes sense for a one-chapter book.
            const QString name = whole.captured(QStringLiteral("book"));
            const BookMatch match = findScriptureBook(name);
            if (!match.book) {
                const QStringList words = name.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (qsizetype n = 1; n < words.size(); ++n)
                    if (findScriptureBook(words.first(n).join(QLatin1Char(' '))).book)
                        return fail(QStringLiteral("can't read '%1'").arg(part));   // "John three"
                return fail(unknownBookError(name, match));
            }
            if (match.book->chapters != 1)
                return fail(QStringLiteral("'%1' needs a chapter").arg(part));
            book = match.book;
            ranges << VerseRange{QString::fromLatin1(book->code), 1, std::nullopt, 1, std::nullopt};
            wholeFromOne = false;
            continue;
        }

        const bool named = m.hasCaptured(QStringLiteral("book"));
        if (named) {
            const BookMatch match = findScriptureBook(m.captured(QStringLiteral("book")));
            if (!match.book)
                return fail(unknownBookError(m.captured(QStringLiteral("book")), match));
            book = match.book;
        } else if (!book) {
            return fail(QStringLiteral("'%1' needs a book name").arg(part));
        }
        // In "Jude 1, 2" and "Jude 1; Jude 3", more verses of the book follow, so the 1 is verse 1.
        if (wholeFromOne && ranges.last().book == QLatin1String(book->code))
            ranges.last().startVerse = ranges.last().endVerse = 1;

        const QString code = QString::fromLatin1(book->code);
        const int c1 = m.captured(QStringLiteral("c1")).toInt();
        const std::optional<int> v1 = number(m, "v1"), c2 = number(m, "c2"), n2 = number(m, "n2");
        // After a comma a bare number is a verse, if the part before named verses.
        const VerseRange *previous = named || ranges.isEmpty() ? nullptr : &ranges.last();
        const bool bareVerse = previous && afterComma && !v1 && previous->startVerse;

        VerseRange r;
        wholeFromOne = false;
        if (book->chapters == 1 && !v1 && !bareVerse) {
            wholeFromOne = c1 == 1 && !c2 && !n2;
            r = wholeFromOne ? VerseRange{code, 1, std::nullopt, 1, std::nullopt}   // "Jude 1": the whole book
                             : VerseRange{code, 1, c1, c2.value_or(1), n2.value_or(c1)};   // "Jude 3", "Jude 3-5"
        } else if (bareVerse) {   // "John 3:16, 18-20"
            const int chapter = previous->endChapter;
            r = {code, chapter, c1, c2.value_or(chapter), n2.value_or(c1)};
        } else if (!v1) {         // chapters: "Ps 23", "Gen 1-2"
            if (c2)
                return fail(QStringLiteral("can't read '%1'").arg(part));
            r = {code, c1, std::nullopt, n2.value_or(c1), std::nullopt};
        } else {                  // "John 3:16", "3:16-18", "3:16-4:2"
            r = {code, c1, v1, c2.value_or(c1), n2 ? n2 : v1};
        }
        if (book->chapters == 1 && (r.startChapter != 1 || r.endChapter != 1))
            return fail(QStringLiteral("%1 has one chapter").arg(QString::fromLatin1(book->name)));
        if (lastVerse(r) < firstVerse(r))
            return fail(QStringLiteral("'%1' ends before it starts").arg(part));
        ranges << r;
    }
    return {ranges, {}};
}

QString formatReference(const QList<VerseRange> &ranges)
{
    QString out;
    const VerseRange *previous = nullptr;
    for (qsizetype i = 0; i < ranges.size(); ++i) {
        const VerseRange &r = ranges[i];
        QString text = rangeText(r);
        // parseReference reads "Jude 1" as the whole book unless more verses of the book follow, as in "Jude 1, 2".
        const bool versesFollow = i + 1 < ranges.size() && continuesBook(r, ranges[i + 1]);
        if (oneChapter(r) && r.startVerse == 1 && r.endVerse == 1 && !versesFollow)
            text = QStringLiteral("1:1");
        if (previous && continuesBook(*previous, r)) {
            // parseReference reads a bare number after a comma as a verse in the chapter before.
            const bool sameChapter = previous->endVerse && r.startVerse && r.startChapter == previous->endChapter
                                     && r.endChapter == r.startChapter;
            out += sameChapter ? QStringLiteral(", ") + span(*r.startVerse, *r.endVerse) : QStringLiteral("; ") + text;
        } else {
            const ScriptureBook *book = scriptureBookByCode(r.book);
            QString name = book ? QString::fromLatin1(book->name) : r.book;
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

ReadReference readReference(const QString &text)
{
    ReadReference out;
    out.written = text.trimmed();
    if (out.written.isEmpty()) {
        out.error = QStringLiteral("Type a reference, such as Romans 8:28-39.");
        return out;
    }
    ParsedReference parsed = parseReference(out.written);
    out.error = parsed.error;
    if (parsed.ok()) {
        out.ranges = std::move(parsed.ranges);
        out.display = formatReference(out.ranges);
    }
    return out;
}

TranslatedReference readReference(const QString &text, const QStringList &translations)
{
    ReadReference whole = readReference(text);
    if (whole.ok() || translations.isEmpty())
        return {std::move(whole), {}};
    QStringList names;
    for (const QString &t : translations)
        names << QRegularExpression::escape(t);
    // The shortest reference wins, so "NIV 84" is found before a translation called "84".
    const QRegularExpression ending(QStringLiteral("^(.+?)(?:\\s+(%1)|\\s*\\(\\s*(%1)\\s*\\))$").arg(names.join(u'|')),
                                    QRegularExpression::CaseInsensitiveOption
                                        | QRegularExpression::UseUnicodePropertiesOption);
    const QRegularExpressionMatch m = ending.match(whole.written);
    if (!m.hasMatch())
        return {std::move(whole), {}};
    ReadReference read = readReference(m.captured(1));
    if (!read.ok())
        return {std::move(whole), {}};
    const QString typed = m.hasCaptured(2) ? m.captured(2) : m.captured(3);
    const auto named = std::find_if(translations.cbegin(), translations.cend(),
                                    [&](const QString &t) { return t.compare(typed, Qt::CaseInsensitive) == 0; });
    return {std::move(read), named != translations.cend() ? *named : typed};
}

QString shownReference(const QString &reference)
{
    const ReadReference read = readReference(reference);
    return read.ok() ? read.display : read.written;
}

bool sameVerses(const QString &a, const QString &b)
{
    const ReadReference x = readReference(a);
    const ReadReference y = readReference(b);
    return x.ok() && y.ok() && joinedSpans(x.ranges) == joinedSpans(y.ranges);
}

} // namespace visualis

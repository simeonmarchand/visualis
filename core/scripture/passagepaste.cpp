#include "passagepaste.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <optional>

namespace visualis {

namespace {

// How many verses a number may skip and still be read as a verse number, so a verse the
// paste leaves out shows as a mismatch rather than as text.
constexpr int kMaxSkip = 3;

// About twice Psalm 119 with a site's footnotes; kMaxScriptureVerses verses fit well within it.
constexpr qsizetype kMaxPasteLength = 100'000;

QString normalize(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    for (const QChar c : {QChar('\r'), QChar(0x2028), QChar(0x2029)})
        text.replace(c, QChar('\n'));
    for (const QChar c : {QChar(0x00A0), QChar(0x202F), QChar(0x2009), QChar('\t')})
        text.replace(c, QChar(' '));
    for (const QChar c : {QChar(0x200B), QChar(0xFEFF)})
        text.remove(c);
    // Rich text pasted as plain text keeps superscript verse numbers as these.
    static const QString superscripts = QStringLiteral("⁰¹²³⁴⁵⁶⁷⁸⁹");
    for (qsizetype i = 0; i < superscripts.size(); ++i)
        text.replace(superscripts[i], QChar(char16_t(u'0' + i)));
    return text;
}

QString quoted(const QString &line)
{
    const QString s = line.simplified();
    return QLatin1Char('"') + (s.size() > 60 ? s.left(59) + QChar(0x2026) : s) + QLatin1Char('"');
}

QString verseName(const QString &book, int chapter, int verse)
{
    return formatReference({VerseRange{book, chapter, verse, chapter, verse}});
}

// "John 3:16-18 KJV", "Romans 8:28-30 (KJV)", "— Romans 8:28 NLT", "John 3:14-18 King James Version".
bool isReference(const QString &line)
{
    static const QRegularExpression dash(QStringLiteral("^[—–-]\\s*"));
    static const QRegularExpression translation(
        QStringLiteral("\\s+(?:\\(?[A-Z][A-Za-z0-9]{1,7}\\)?|[A-Z][\\w ]*\\b(?:Version|Bible|Translation)\\b.*)$"));
    QString s = line.trimmed();
    s.remove(dash);
    if (s.isEmpty())
        return false;
    if (parseReference(s).ok())
        return true;
    s.remove(translation);
    return !s.isEmpty() && parseReference(s).ok();
}

bool isLink(const QString &line)
{
    static const QRegularExpression link(QStringLiteral("^(?:https?://|www\\.)\\S+$"), QRegularExpression::CaseInsensitiveOption);
    return link.match(line.trimmed()).hasMatch();
}

// Copyright notices and the translation's name: "King James Version (KJV)", "Public Domain".
bool isCredit(const QString &line)
{
    static const QRegularExpression notice(
        QStringLiteral("©|\\(c\\)|\\bcopyright\\b|\\bpublic domain\\b|\\ball rights reserved\\b|\\bused by permission\\b|\\btrademark"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression name(
        QStringLiteral("^[A-Z][\\w’' .-]{2,60}(?:\\([A-Z0-9]{2,8}\\)|\\b(?:Version|Bible|Translation))$"));
    const QString s = line.trimmed();
    return notice.match(s).hasMatch() || name.match(s).hasMatch();
}

// A footnote or cross-reference entry from a site's list below the text: "8:29 The word…".
bool isNoteEntry(const QString &line)
{
    static const QRegularExpression entry(QStringLiteral("^\\d{1,3}:\\d{1,3}\\b"));
    return entry.match(line.trimmed()).hasMatch();
}

bool isNotesSection(const QString &line)
{
    static const QRegularExpression section(QStringLiteral("^(?:footnotes|cross[ -]references)$"),
                                            QRegularExpression::CaseInsensitiveOption);
    return section.match(line.trimmed()).hasMatch();
}

bool startsWithNumber(const QString &line)
{
    static const QRegularExpression start(QStringLiteral("^\\s*\\[?\\d"));
    return start.match(line).hasMatch();
}

// A section heading between verses: short, capitalized, no closing punctuation, and the line
// after it starts with a number.
bool isHeading(const QString &line, const QString &next)
{
    const QString s = line.trimmed();
    static const QRegularExpression closing(QStringLiteral("[.,;:!?”’\"')\\]]$"));
    return !s.isEmpty() && s.size() <= 80 && s.front().isUpper() && !closing.match(s).hasMatch()
           && startsWithNumber(next);
}

// Why `line` isn't scripture, as a warning, or nothing when it may be. `inNotes` turns on at
// a site's footnotes or cross-references section, which runs to the end of the paste.
std::optional<QString> nonScripture(const QString &line, const QString &next, const QSet<int> &chapters,
                                    bool &inNotes)
{
    static const QRegularExpression chapterLabel(QStringLiteral("^\\d{1,3}$"));
    const QString s = line.trimmed();
    const bool numbered = startsWithNumber(s);
    if (isNotesSection(s)) {
        inNotes = true;
        return QStringLiteral("Dropped %1.").arg(quoted(s));
    }
    if (isLink(s))
        return QStringLiteral("Dropped the link %1.").arg(quoted(s));
    if (!numbered && isReference(s))
        return QStringLiteral("Dropped the reference %1.").arg(quoted(s));
    if (!numbered && isCredit(s))
        return QStringLiteral("Dropped the credit line %1.").arg(quoted(s));
    if (inNotes || isNoteEntry(s))
        return QStringLiteral("Dropped the note %1.").arg(quoted(s));
    if (s.compare(QLatin1String("Read full chapter"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("Dropped %1.").arg(quoted(s));
    if (chapterLabel.match(s).hasMatch() && chapters.contains(s.toInt()))
        return QStringLiteral("Dropped the chapter number %1.").arg(quoted(s));
    if (isHeading(s, next))
        return QStringLiteral("Dropped the heading %1.").arg(quoted(s));
    return std::nullopt;
}

// The paste without its non-scripture lines, each reported. A dropped line leaves a blank
// one, so a heading still starts a paragraph.
QString scriptureLines(const QString &text, const QList<VerseRange> &expected, QStringList &warnings)
{
    QSet<int> chapters;
    for (const VerseRange &r : expected)
        for (int ch = r.startChapter; ch <= r.endChapter; ++ch)
            chapters.insert(ch);

    const QStringList lines = text.split(QLatin1Char('\n'));
    QStringList body;
    bool inNotes = false;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (lines[i].trimmed().isEmpty()) {
            body << QString();
            continue;
        }
        QString next;
        for (qsizetype j = i + 1; j < lines.size() && next.isEmpty(); ++j)
            next = lines[j].trimmed();
        if (const auto dropped = nonScripture(lines[i], next, chapters, inNotes)) {
            warnings << *dropped;
            body << QString();
        } else {
            body << lines[i];
        }
    }
    return body.join(QLatin1Char('\n')).trimmed();
}

// YouVersion's one-verse copy, “text” John 3:16 KJV: drops the reference and the quotes.
void dropQuotedReference(QString &body, QStringList &warnings)
{
    const qsizetype closing = std::max(body.lastIndexOf(QChar(u'”')), body.lastIndexOf(QLatin1Char('"')));
    const QString after = body.mid(closing + 1);
    if (closing <= 0 || after.contains(QLatin1Char('\n')) || !isReference(after))
        return;
    warnings << QStringLiteral("Dropped the reference %1.").arg(quoted(after));
    body = body.left(closing + 1);
    static const QRegularExpression wrapped(QStringLiteral("^[“\"]([^“”\"]*)[”\"]$"));
    if (const auto w = wrapped.match(body); w.hasMatch())
        body = w.captured(1);
}

// A number in the pasted text that may mark a verse.
struct Candidate {
    qsizetype start = 0;   // where the marker starts in the body
    qsizetype end = 0;     // where the verse text after it starts
    int number = 0;
    // At a line's start, in brackets, touching the text ("16For") or after punctuation: where
    // verse numbers sit. A number after a word ("took 12 loaves") is weak.
    bool strong = false;
    // A strong number the same comes later, before a strong one greater by 1: a weak number
    // is then text, since the verse number is still ahead.
    bool shadowed = false;
};

QList<Candidate> candidates(const QString &body)
{
    static const QRegularExpression marker(
        QStringLiteral("(?<![^\\s“\"‘'(\\[\\]])(\\[)?(\\d{1,3})(?(1)\\])(\\.)?(?=[\\s\\p{L}“\"‘'(\\[]|$)"));
    QList<Candidate> out;
    for (auto it = marker.globalMatch(body); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        qsizetype before = m.capturedStart() - 1;
        while (before >= 0 && body[before] == QLatin1Char(' '))
            --before;
        const bool lineStart = before < 0 || body[before] == QLatin1Char('\n');
        if (m.hasCaptured(3) && !lineStart)
            continue;   // "28. " numbers a line, not a sentence's end
        const bool touching = m.capturedEnd() < body.size() && body[m.capturedEnd()].isLetter();
        const bool afterPunctuation = !lineStart && !body[before].isLetterOrNumber();
        Candidate c;
        c.start = m.capturedStart();
        c.end = m.capturedEnd();
        c.number = m.captured(2).toInt();
        c.strong = lineStart || m.hasCaptured(1) || touching || afterPunctuation;
        out << c;
    }
    // Backwards, remembering where each number last appeared strong.
    QHash<int, qsizetype> nextStrong;
    for (qsizetype i = out.size() - 1; i >= 0; --i) {
        Candidate &c = out[i];
        if (c.strong) {
            nextStrong[c.number] = i;
        } else {
            const qsizetype same = nextStrong.value(c.number, -1), after = nextStrong.value(c.number + 1, -1);
            c.shadowed = same >= 0 && (after < 0 || same < after);
        }
    }
    return out;
}

struct Place {
    int range = 0;
    int chapter = 0;
    int verse = 0;
};

struct Marker {
    Candidate candidate;
    Place place;
};

// Where verse number `n` puts the first verse of `r`, if it can: its first verse, or Bible
// Gateway's chapter number standing for verse 1.
std::optional<Place> rangeStart(const VerseRange &r, int index, int n)
{
    if (r.startVerse && *r.startVerse != 1)
        return n == *r.startVerse ? std::optional(Place{index, r.startChapter, n}) : std::nullopt;
    if (n == 1 || n == r.startChapter)
        return Place{index, r.startChapter, 1};
    return std::nullopt;
}

// Where `n` falls as the paste's first verse number: in the first range that holds it.
std::optional<Place> firstPlace(const QList<VerseRange> &ranges, int n)
{
    for (int i = 0; i < ranges.size(); ++i) {
        const VerseRange &r = ranges[i];
        if (auto start = rangeStart(r, i, n))
            return start;
        const int lo = r.startVerse.value_or(1);
        const bool bounded = r.endVerse && r.endChapter == r.startChapter;
        if (n >= lo && (!bounded || n <= *r.endVerse))
            return Place{i, r.startChapter, n};
    }
    return std::nullopt;
}

// Where `c` goes after `at`, or nothing when it's a number in the text.
std::optional<Place> nextPlace(const QList<VerseRange> &ranges, const Place &at, const Candidate &c)
{
    const int n = c.number;
    if (!c.strong) {   // only as the very next verse
        if (n != at.verse + 1 || c.shadowed)
            return std::nullopt;
        return Place{at.range, at.chapter, n};
    }

    std::optional<Place> following;
    for (int i = at.range + 1; i < ranges.size() && !following; ++i)
        following = rangeStart(ranges[i], i, n);
    const VerseRange &r = ranges[at.range];
    const bool rangeDone = r.endVerse && at.chapter == r.endChapter && at.verse >= *r.endVerse;
    if (rangeDone && following)
        return following;
    if (n > at.verse && n <= at.verse + 1 + kMaxSkip)
        return Place{at.range, at.chapter, n};
    if (following)
        return following;
    if (n == 1 || (n == at.chapter + 1 && r.endChapter > at.chapter))
        return Place{at.range, at.chapter + 1, 1};
    return std::nullopt;
}

// The numbers in `body` that the reference expects as verse numbers, in order. When none
// fits, the first strong number starts the walk, so the mismatch can be shown.
QList<Marker> placeMarkers(const QString &body, const QList<VerseRange> &expected)
{
    const QList<Candidate> all = candidates(body);
    QList<Marker> markers;
    for (const Candidate &c : all) {
        const std::optional<Place> at = markers.isEmpty() ? firstPlace(expected, c.number)
                                                          : nextPlace(expected, markers.last().place, c);
        if (at)
            markers << Marker{c, *at};
    }
    if (markers.isEmpty()) {
        const auto strong = std::find_if(all.begin(), all.end(), [](const Candidate &c) { return c.strong; });
        if (strong != all.end())
            markers << Marker{*strong, Place{0, expected[0].startChapter, strong->number}};
    }
    return markers;
}

bool inRange(const VerseRange &r, const QString &book, int chapter, int verse)
{
    if (book != r.book || chapter < r.startChapter || chapter > r.endChapter)
        return false;
    if (chapter == r.startChapter && r.startVerse && verse < *r.startVerse)
        return false;
    return !(chapter == r.endChapter && r.endVerse && verse > *r.endVerse);
}

bool isSingleVerse(const QList<VerseRange> &ranges)
{
    if (ranges.size() != 1)
        return false;
    const VerseRange &r = ranges[0];
    return r.startVerse && r.endVerse && r.startChapter == r.endChapter && *r.startVerse == *r.endVerse;
}

// Consecutive verses as ranges: 24, 25, 27 -> 24–25, 27.
QList<VerseRange> runs(const QList<Verse> &verses)
{
    QList<VerseRange> out;
    for (const Verse &v : verses) {
        if (!out.isEmpty() && out.last().book == v.book && out.last().endChapter == v.chapter
            && *out.last().endVerse + 1 == v.verse)
            out.last().endVerse = v.verse;
        else
            out << VerseRange{v.book, v.chapter, v.verse, v.chapter, v.verse};
    }
    return out;
}

// What the reference names that the passage lacks, as sentences for the operator.
QStringList absent(const QList<VerseRange> &expected, const QList<Verse> &verses)
{
    using Chapter = std::pair<QString, int>;
    QSet<std::pair<Chapter, int>> have;
    QHash<Chapter, int> last;   // the chapter's last verse in the paste
    for (const Verse &v : verses) {
        const Chapter chapter{v.book, v.chapter};
        have.insert({chapter, v.verse});
        last[chapter] = std::max(last.value(chapter), v.verse);
    }
    QList<Verse> lacking;
    QStringList out;
    for (const VerseRange &r : expected) {
        for (int ch = r.startChapter; ch <= r.endChapter; ++ch) {
            const Chapter chapter{r.book, ch};
            const int lo = ch == r.startChapter ? r.startVerse.value_or(1) : 1;
            const int hi = ch == r.endChapter && r.endVerse ? *r.endVerse : last.value(chapter);
            if (hi == 0) {   // an open-ended chapter the paste has none of
                const QString whole = formatReference({VerseRange{r.book, ch, std::nullopt, ch, std::nullopt}});
                out << (lo == 1 ? QStringLiteral("%1 isn't in the pasted text.").arg(whole)
                                : QStringLiteral("%1 from verse %2 on isn't in the pasted text.").arg(whole).arg(lo));
                continue;
            }
            for (int v = lo; v <= hi; ++v)
                if (!have.contains({chapter, v}))
                    lacking << Verse{r.book, ch, v};
        }
    }
    if (!lacking.isEmpty())
        out.prepend(QStringLiteral("%1 isn't in the pasted text.").arg(formatReference(runs(lacking))));
    return out;
}

// The text of one verse as pasted: marks dropped (and reported), lines as poetry breaks.
Verse verseFrom(QString raw, const QString &book, int chapter, int number, QStringList &warnings)
{
    static const QRegularExpression mark(QStringLiteral("\\[[a-z]{1,3}\\]|\\([A-Z]{1,3}\\)|[†‡]"));
    const QString name = verseName(book, chapter, number);
    for (auto it = mark.globalMatch(raw); it.hasNext();) {
        const QString m = it.next().captured();
        const QString kind = m.startsWith('(') ? QStringLiteral("cross-reference") : QStringLiteral("footnote");
        warnings << QStringLiteral("Dropped %1 \"%2\" in %3.").arg(kind, m, name);
    }
    raw.remove(mark);

    static const QRegularExpression beforePunctuation(QStringLiteral(" ([,.;:!?’”)])"));
    QStringList lines;
    for (const QString &line : raw.split(QLatin1Char('\n'))) {
        QString s = line.simplified();
        s.replace(beforePunctuation, QStringLiteral("\\1"));
        if (!s.isEmpty())
            lines << s;
    }
    Verse v;
    v.book = book;
    v.chapter = chapter;
    v.verse = number;
    v.text = lines.join(QLatin1Char(' '));
    QStringList escaped;
    for (const QString &line : std::as_const(lines))
        escaped << line.toHtmlEscaped();
    v.markup = escaped.join(QStringLiteral("<br>"));
    v.missing = v.text.isEmpty();
    if (v.missing)
        warnings << QStringLiteral("%1 has no text, so it shows as missing.").arg(name);
    return v;
}

// The verses between the markers; text before the first is dropped, line by line.
QList<Verse> versesAt(const QString &body, const QList<Marker> &markers, const QList<VerseRange> &expected,
                      QStringList &warnings)
{
    for (const QString &line : body.left(markers[0].candidate.start).split(QLatin1Char('\n')))
        if (!line.trimmed().isEmpty())
            warnings << QStringLiteral("Dropped the heading %1 before the first verse.").arg(quoted(line));
    static const QRegularExpression paragraphEnd(QStringLiteral("\\n\\s*\\n\\s*$"));
    QList<Verse> verses;
    QString previousRaw;
    for (qsizetype k = 0; k < markers.size(); ++k) {
        const Marker &m = markers[k];
        const qsizetype end = k + 1 < markers.size() ? markers[k + 1].candidate.start : body.size();
        const QString raw = body.mid(m.candidate.end, end - m.candidate.end);
        Verse v = verseFrom(raw, expected[m.place.range].book, m.place.chapter, m.place.verse, warnings);
        v.paragraph = k > 0 && paragraphEnd.match(previousRaw).hasMatch();
        verses << v;
        previousRaw = raw;
    }
    return verses;
}

} // namespace

PastedPassage parsePastedPassage(const QString &text, const QList<VerseRange> &expected)
{
    PastedPassage out;
    out.passage.ranges = expected;
    if (expected.isEmpty()) {
        out.mismatches << QStringLiteral("The reading has no reference to match the verses against.");
        return out;
    }
    // The dialog parses on each edit, on the GUI thread.
    if (text.size() > kMaxPasteLength)
        out.warnings << QStringLiteral("Only the first %L1 characters were read.").arg(kMaxPasteLength);

    QString body = scriptureLines(normalize(text.left(kMaxPasteLength)), expected, out.warnings);
    dropQuotedReference(body, out.warnings);
    if (body.isEmpty()) {
        out.mismatches << QStringLiteral("The pasted text has no verses.");
        return out;
    }

    QList<Verse> verses;
    if (const QList<Marker> markers = placeMarkers(body, expected); !markers.isEmpty()) {
        verses = versesAt(body, markers, expected, out.warnings);
    } else if (isSingleVerse(expected)) {
        const VerseRange &r = expected[0];
        verses << verseFrom(body, r.book, r.startChapter, *r.startVerse, out.warnings);
    } else {
        out.mismatches << QStringLiteral("The pasted text has no verse numbers to match against %1.")
                              .arg(formatReference(expected));
        return out;
    }

    QList<Verse> outside;
    for (const Verse &v : std::as_const(verses)) {
        const bool named = std::any_of(expected.begin(), expected.end(), [&](const VerseRange &r) {
            return inRange(r, v.book, v.chapter, v.verse);
        });
        (named ? out.passage.verses : outside) << v;
    }
    if (std::all_of(verses.begin(), verses.end(), [](const Verse &v) { return v.missing; }))
        out.mismatches << QStringLiteral("The pasted text has verse numbers but no verse text.");
    out.mismatches << absent(expected, out.passage.verses);
    if (!outside.isEmpty())
        out.mismatches << QStringLiteral("The pasted text has %1, which %2 doesn't include; it was left out.")
                              .arg(formatReference(runs(outside)), formatReference(expected));
    return out;
}

} // namespace visualis

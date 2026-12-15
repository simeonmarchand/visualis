#include "passagepaste.h"

#include <QHash>
#include <QMap>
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
    // Rich text pasted as plain text keeps superscript verse numbers as these. One touching
    // the word or punctuation before it ("flesh¹") is a footnote mark, left for noteMarks().
    static const QString superscripts = QStringLiteral("⁰¹²³⁴⁵⁶⁷⁸⁹");
    const QString original = text;
    bool footnote = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const qsizetype digit = superscripts.indexOf(original[i]);
        if (digit < 0)
            continue;
        if (i == 0 || !superscripts.contains(original[i - 1]))   // a run's first digit
            footnote = i > 0 && !original[i - 1].isSpace();
        if (!footnote)
            text[i] = QChar(char16_t(u'0' + digit));
    }
    return text;
}

// Footnote letters "[a]", cross-reference letters "(A)" or "(AB)", footnote symbols and
// superscript footnote digits.
const QRegularExpression &noteMarks()
{
    static const QRegularExpression marks(QStringLiteral("\\[[a-z]{1,3}\\]|\\([A-Z]{1,3}\\)|[†‡]|[⁰¹²³⁴⁵⁶⁷⁸⁹]+"));
    return marks;
}

// References and credit lines are short, and the patterns for them would backtrack on a
// long line.
constexpr qsizetype kMaxLabelLength = 120;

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
    if (s.isEmpty() || s.size() > kMaxLabelLength)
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

bool startsWithNumber(const QString &line)
{
    static const QRegularExpression start(QStringLiteral("^\\s*\\[?\\d"));
    return start.match(line).hasMatch();
}

// Copyright notices and the translation's name: "King James Version (KJV)", "Public Domain".
// Judged on the line as pasted, marks and all: stripping "(MSG)" as a cross-reference would
// leave "The Message" looking like scripture. The name's abbreviation has a space before it,
// which Bible Gateway's cross-reference letters ("want.(AB)") don't.
bool isCredit(const QString &line)
{
    // A name may start with a year or an ordinal ("1599 Geneva Bible", "21st Century King
    // James Version"); any other number starts a verse, which is never a credit.
    static const QRegularExpression numberedName(QStringLiteral("^\\s*(?:\\d{4}|\\d{1,3}(?:st|nd|rd|th))\\s"));
    if (startsWithNumber(line) && !numberedName.match(line).hasMatch())
        return false;
    // "(c)" only with a year: "(C)" alone is Bible Gateway's third cross-reference.
    static const QRegularExpression notice(
        QStringLiteral("©|\\(c\\)\\s*\\d{4}|\\bcopyright\\b|\\bpublic domain\\b|\\ball rights reserved\\b|\\bused by permission\\b|\\btrademark"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression name(
        QStringLiteral("^[A-Z0-9][\\w’' .,-]{2,60}(?:\\s\\([A-Z0-9]{2,8}\\)|\\b(?:Version|Bible|Translation))$"));
    const QString s = line.trimmed();
    return notice.match(s).hasMatch() || (s.size() <= kMaxLabelLength && name.match(s).hasMatch());
}

// A footnote or cross-reference entry from a site's list below the text: "8:29 The word…".
bool isNoteEntry(const QString &line)
{
    static const QRegularExpression entry(QStringLiteral("^\\d{1,3}:\\d{1,3}\\b"));
    return entry.match(line.trimmed()).hasMatch();
}

// Inside a notes section, a cross-reference entry may start with its book's name, digit and
// all: "1 Corinthians 13:4 : Proverbs 10:12".
bool isBookNoteEntry(const QString &line)
{
    static const QRegularExpression entry(QStringLiteral("^(?:[1-3] )?\\p{L}[\\p{L} .]*\\s\\d{1,3}:\\d{1,3}\\b"));
    return entry.match(line.trimmed()).hasMatch();
}

bool isNotesSection(const QString &line)
{
    static const QRegularExpression section(QStringLiteral("^(?:footnotes|cross[ -]references)$"),
                                            QRegularExpression::CaseInsensitiveOption);
    return section.match(line.trimmed()).hasMatch();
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
// a site's footnotes or cross-references section, and off at the next passage's reference
// line or at a verse.
std::optional<QString> nonScripture(const QString &line, const QString &next, const QSet<int> &chapters,
                                    bool &inNotes)
{
    static const QRegularExpression chapterLabel(QStringLiteral("^\\d{1,3}$"));
    // Judged without its marks: a poetry line ending "(C)" isn't a copyright line.
    const QString s = QString(line).remove(noteMarks()).trimmed();
    if (s.isEmpty())
        return QStringLiteral("Dropped %1.").arg(quoted(line));
    const bool numbered = startsWithNumber(s);
    const bool reference = isReference(s);
    if (inNotes && (reference || (numbered && !isNoteEntry(s) && !isBookNoteEntry(s))))
        inNotes = false;
    if (isNotesSection(s)) {
        inNotes = true;
        return QStringLiteral("Dropped %1.").arg(quoted(line));
    }
    if (isLink(s))
        return QStringLiteral("Dropped the link %1.").arg(quoted(line));
    // A verse line never reads as a whole reference, so one starting with a digit
    // ("1 Corinthians 13") is still a reference line.
    if (reference)
        return QStringLiteral("Dropped the reference %1.").arg(quoted(line));
    if (isCredit(line))
        return QStringLiteral("Dropped the credit line %1.").arg(quoted(line));
    if (inNotes || isNoteEntry(s))
        return QStringLiteral("Dropped the note %1.").arg(quoted(line));
    if (s.compare(QLatin1String("Read full chapter"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("Dropped %1.").arg(quoted(line));
    if (chapterLabel.match(s).hasMatch() && chapters.contains(s.toInt()))
        return QStringLiteral("Dropped the chapter number %1.").arg(quoted(line));
    if (isHeading(s, next))
        return QStringLiteral("Dropped the heading %1.").arg(quoted(line));
    return std::nullopt;
}

// The paste without its non-scripture lines, each reported. A dropped line leaves a blank
// one, so a heading still starts a paragraph.
struct ScriptureLines {
    QString body;
    QList<std::pair<qsizetype, QString>> dropped;   // where in `body` each dropped line was, and the line
    bool endsInScripture = false;                   // the paste's last line was kept
};

ScriptureLines scriptureLines(const QString &text, const QList<VerseRange> &expected, QStringList &warnings)
{
    QSet<int> chapters;
    for (const VerseRange &r : expected)
        for (int ch = r.startChapter; ch <= r.endChapter; ++ch)
            chapters.insert(ch);

    ScriptureLines out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    QStringList body;
    qsizetype at = 0;   // where the line starts in the joined body
    bool inNotes = false;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString &line = lines[i];
        QString kept;
        if (!line.trimmed().isEmpty()) {
            QString next;
            for (qsizetype j = i + 1; j < lines.size() && next.isEmpty(); ++j)
                next = lines[j].trimmed();
            if (const auto dropped = nonScripture(line, next, chapters, inNotes)) {
                warnings << *dropped;
                out.dropped.append({at, line.trimmed()});
                out.endsInScripture = false;
            } else {
                kept = line;
                out.endsInScripture = true;
            }
        }
        body << kept;
        at += kept.size() + 1;
    }
    out.body = body.join(QLatin1Char('\n'));
    qsizetype lead = 0;
    while (lead < out.body.size() && out.body[lead].isSpace())
        ++lead;
    out.body = out.body.mid(lead).trimmed();
    for (auto &dropped : out.dropped)
        dropped.first -= lead;
    return out;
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
    // At a line's start, in brackets, touching a capital ("16For") or after a sentence's end:
    // where verse numbers sit. One after a word or comma ("took 12 loaves", ", 4 men") is weak.
    bool strong = false;
    // A strong number the same comes later, before a strong one greater by 1: a weak number
    // is then text, since the verse number is still ahead.
    bool shadowed = false;
};

QList<Candidate> candidates(const QString &body)
{
    static const QRegularExpression marker(
        QStringLiteral("(?<![^\\s“\"‘'(\\[\\]])(\\[)?(\\d{1,3})(?!(?:st|nd|rd|th)\\b)(?(1)\\])(\\.)?(?=[\\s\\p{L}“\"‘'(\\[]|$)"));
    QList<Candidate> out;
    for (auto it = marker.globalMatch(body); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        qsizetype before = m.capturedStart() - 1;
        while (before >= 0 && body[before] == QLatin1Char(' '))
            --before;
        const bool lineStart = before < 0 || body[before] == QLatin1Char('\n');
        if (m.hasCaptured(3) && !lineStart)
            continue;   // "28. " numbers a line, not a sentence's end
        const bool touching = m.capturedEnd() < body.size() && body[m.capturedEnd()].isUpper();
        static const QString sentenceEnd = QStringLiteral(".!?;:”’\"')]");
        const bool afterPunctuation = !lineStart && sentenceEnd.contains(body[before]);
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
// Gateway's chapter number standing for verse 1 where `chapterNumber` allows it.
std::optional<Place> rangeStart(const VerseRange &r, int index, int n, bool chapterNumber = true)
{
    if (r.startVerse && *r.startVerse != 1)
        return n == *r.startVerse ? std::optional(Place{index, r.startChapter, n}) : std::nullopt;
    if (n == 1 || (chapterNumber && n == r.startChapter))
        return Place{index, r.startChapter, 1};
    return std::nullopt;
}

// Where `n` falls as the paste's first verse number: in the first range that holds it. It's
// the chapter number in place of verse 1 unless `followsOn`, a strong n+1 comes before any 2:
// "Romans 8" pasted from "8 So then… 9 But" starts at verse 8.
std::optional<Place> firstPlace(const QList<VerseRange> &ranges, int n, bool followsOn)
{
    for (int i = 0; i < ranges.size(); ++i) {
        const VerseRange &r = ranges[i];
        if (auto start = rangeStart(r, i, n, !followsOn))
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
// fits, the first strong number starts the walk, so the mismatch can be shown. A strong
// number for a verse already placed in this chapter goes in `twice`, for the operator.
QList<Marker> placeMarkers(const QString &body, const QList<VerseRange> &expected, QStringList &twice)
{
    const QList<Candidate> all = candidates(body);
    // For the first marker: after each candidate, where the next 2 of any kind is and where a
    // strong n+1 is, found in one backward pass so a long paste with no match stays linear.
    QList<qsizetype> nextTwo(all.size(), -1), nextStrongFollower(all.size(), -1);
    {
        qsizetype two = -1;
        QHash<int, qsizetype> strongAt;
        for (qsizetype i = all.size() - 1; i >= 0; --i) {
            nextTwo[i] = two;
            nextStrongFollower[i] = strongAt.value(all[i].number + 1, -1);
            if (all[i].number == 2)
                two = i;
            if (all[i].strong)
                strongAt[all[i].number] = i;
        }
    }
    QList<Marker> markers;
    qsizetype chapterStart = 0;   // the current chapter's first marker
    for (qsizetype i = 0; i < all.size(); ++i) {
        const Candidate &c = all[i];
        std::optional<Place> at;
        if (markers.isEmpty()) {
            // Any 2 stops the look-ahead, weak ones too: verse 2's number often follows verse
            // 1's closing comma. Only a strong n+1 follows on: a weak one may be a number in
            // verse 1's text ("the 3 of them"). Either wrong guess shows as a mismatch.
            const bool followsOn = nextStrongFollower[i] >= 0
                                   && (nextTwo[i] < 0 || nextStrongFollower[i] < nextTwo[i]);
            at = firstPlace(expected, c.number, followsOn);
        } else {
            at = nextPlace(expected, markers.last().place, c);
        }
        if (at) {
            const Place *last = markers.isEmpty() ? nullptr : &markers.last().place;
            if (last && (at->range != last->range || at->chapter != last->chapter))
                chapterStart = markers.size();
            markers << Marker{c, *at};
        } else if (c.strong && !markers.isEmpty()) {
            const Place &last = markers.last().place;
            if (c.number >= markers[chapterStart].place.verse && c.number <= last.verse) {
                const QString message = QStringLiteral("%1 comes twice in the pasted text.")
                                            .arg(verseName(expected[last.range].book, last.chapter, c.number));
                if (!twice.contains(message))
                    twice << message;
            }
        }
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

// What the reference names that the passage lacks, as sentences for the operator. A whole
// chapter runs to its length in `lengths`; without one, to the paste's last verse, with a
// warning that the end wasn't checked.
QStringList absent(const QList<VerseRange> &expected, const QList<Verse> &verses, const ChapterLengths &lengths,
                   QStringList &warnings)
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
    QStringList hints;   // for a whole chapter the paste ends early: the range it does cover
    QStringList out;
    for (const VerseRange &r : expected) {
        for (int ch = r.startChapter; ch <= r.endChapter; ++ch) {
            const Chapter chapter{r.book, ch};
            const int lo = ch == r.startChapter ? r.startVerse.value_or(1) : 1;
            // A typed end past the count stops where the translation's chapter ends, as a
            // bundled Bible stops at its last verse (#340). The paste is checked up to the count
            // and on to its own last verse, and from a start past the count it must contain at
            // least the start verse. The range ends where the paste ends.
            const int length = lengths.value(chapter);
            const bool typedEnd = ch == r.endChapter && r.endVerse;
            const bool pastCount = typedEnd && length > 0 && *r.endVerse > length;
            const bool toCount = !typedEnd || pastCount;
            const QString whole = formatReference({VerseRange{r.book, ch, std::nullopt, ch, std::nullopt}});
            int hi = toCount ? length : *r.endVerse;
            if (pastCount)
                hi = std::max(length, std::clamp(last.value(chapter), lo, *r.endVerse));
            if (hi == 0) {
                hi = last.value(chapter);
                warnings << QStringLiteral("Couldn't check that the paste reaches the end of %1: no Bible to count "
                                           "its verses.")
                                .arg(whole);
            }
            if (hi == 0) {   // an open-ended chapter the paste has none of
                out << (lo == 1 ? QStringLiteral("%1 isn't in the pasted text.").arg(whole)
                                : QStringLiteral("%1 from verse %2 on isn't in the pasted text.").arg(whole).arg(lo));
                continue;
            }
            const int pastedEnd = last.value(chapter);
            bool gapBeforeEnd = false;
            for (int v = lo; v <= hi; ++v) {
                if (!have.contains({chapter, v})) {
                    lacking << Verse{r.book, ch, v};
                    gapBeforeEnd = gapBeforeEnd || v < pastedEnd;
                }
            }
            // Translations end some chapters sooner than the bundled Bible counts (NRSV ends
            // 2 Corinthians 13 at 13): when only the end is lacking, a typed range skips the count.
            // The whole range with that end, so a range across chapters keeps its start.
            if (toCount && ch == r.endChapter && length > 0 && pastedEnd >= lo && pastedEnd < hi
                && !gapBeforeEnd)
                hints << QStringLiteral("If this translation ends %1 at verse %2, type the reference as %3.")
                             .arg(whole)
                             .arg(pastedEnd)
                             .arg(formatReference(
                                 {VerseRange{r.book, r.startChapter, r.startVerse.value_or(1), ch, pastedEnd}}));
        }
    }
    if (!lacking.isEmpty())
        out.prepend((QStringList{QStringLiteral("%1 isn't in the pasted text.").arg(formatReference(runs(lacking)))}
                     + hints)
                        .join(QLatin1Char(' ')));
    return out;
}

// The text of one verse as pasted: marks dropped (and reported), lines as poetry breaks.
Verse verseFrom(QString raw, const QString &book, int chapter, int number, QStringList &warnings)
{
    const QString name = verseName(book, chapter, number);
    for (auto it = noteMarks().globalMatch(raw); it.hasNext();) {
        const QString m = it.next().captured();
        const QString kind = m.startsWith('(') ? QStringLiteral("cross-reference") : QStringLiteral("footnote");
        warnings << QStringLiteral("Dropped %1 \"%2\" in %3.").arg(kind, m, name);
    }
    raw.remove(noteMarks());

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

PastedPassage parsePastedPassage(const QString &text, const QList<VerseRange> &expected, const ChapterLengths &chapterLengths)
{
    PastedPassage out;
    out.passage.ranges = expected;
    if (expected.isEmpty()) {
        out.mismatches << QStringLiteral("The reading has no reference to match the verses against.");
        return out;
    }
    // The dialog parses on each edit, on the GUI thread.
    const bool cut = text.size() > kMaxPasteLength;
    ScriptureLines lines = scriptureLines(normalize(text.left(kMaxPasteLength)), expected, out.warnings);
    if (cut && lines.endsInScripture)
        out.mismatches << QStringLiteral("The pasted text was cut at %L1 characters, inside the passage. Paste less "
                                         "at a time.")
                              .arg(kMaxPasteLength);
    else if (cut)
        out.warnings << QStringLiteral("Only the first %L1 characters were read.").arg(kMaxPasteLength);
    QString &body = lines.body;
    dropQuotedReference(body, out.warnings);
    if (body.isEmpty()) {
        out.mismatches << QStringLiteral("The pasted text has no verses.");
        return out;
    }

    QList<Verse> verses;
    QList<qsizetype> starts;   // where each of `verses` starts in the body
    QStringList twice;
    if (const QList<Marker> markers = placeMarkers(body, expected, twice); !markers.isEmpty()) {
        verses = versesAt(body, markers, expected, out.warnings);
        for (const Marker &m : markers)
            starts << m.candidate.start;
    } else if (isSingleVerse(expected)) {
        const VerseRange &r = expected[0];
        verses << verseFrom(body, r.book, r.startChapter, *r.startVerse, out.warnings);
    } else {
        out.mismatches << QStringLiteral("The pasted text has no verse numbers to match against %1.")
                              .arg(formatReference(expected));
        return out;
    }

    QList<Verse> outside;
    QList<int> kept;   // for each of `verses`, its index in passage.verses, or -1
    QList<Verse> pastTheEndVerses;   // warned about first: the one warning that says a verse may not belong
    // A whole chapter the paste numbers further than the count, every verse from count+1 to
    // the last there: a translation numbering it that way (NABRE's Malachi 3:1-24, KJV
    // 3:1-18 and 4:1-6) gets through with the range typed out. A gap (an outline item "4.
    // Pray" after Psalm 117:2) is something else, and gets no hint.
    QMap<int, int> furtherEnd;   // index in `expected` -> the paste's last verse in its end chapter
    QSet<std::pair<std::pair<QString, int>, int>> pasted;
    for (const Verse &v : std::as_const(verses))
        pasted.insert({{v.book, v.chapter}, v.verse});
    // How far the pasted verses run on unbroken past each chapter's count, found once per
    // chapter so a long numbered list stays linear.
    QHash<std::pair<QString, int>, int> runEnd;
    const auto unbrokenTo = [&](const QString &book, int chapter, int length) {
        const std::pair<QString, int> key{book, chapter};
        if (const auto it = runEnd.constFind(key); it != runEnd.cend())
            return *it;
        int end = length;
        while (pasted.contains({key, end + 1}))
            ++end;
        return runEnd[key] = end;
    };
    for (const Verse &v : std::as_const(verses)) {
        const int length = chapterLengths.value({v.book, v.chapter});
        const auto range = std::find_if(expected.begin(), expected.end(), [&](const VerseRange &r) {
            return inRange(r, v.book, v.chapter, v.verse);
        });
        // A typed end ("Malachi 3:1-24") is taken as written, past the count or not.
        const bool typedEnd = range != expected.end() && range->endVerse && v.chapter == range->endChapter;
        // In a whole chapter, one past the count is kept: translations number some chapters'
        // ends differently (3 John 1:15 in modern translations, 14 verses in the KJV). Two or
        // more is something else, such as the next chapter or an outline item, and stays outside.
        const bool named = range != expected.end() && (length == 0 || typedEnd || v.verse <= length + 1);
        if (named && length > 0 && v.verse > length)
            pastTheEndVerses << v;
        kept << (named ? int(out.passage.verses.size()) : -1);
        (named ? out.passage.verses : outside) << v;
        if (!named && length > 0 && v.verse > length + 1) {
            const bool unbroken = v.verse <= unbrokenTo(v.book, v.chapter, length);
            for (int i = 0; i < expected.size() && unbroken; ++i) {
                const VerseRange &r = expected[i];
                if (r.book == v.book && v.chapter == r.endChapter && !r.endVerse)
                    furtherEnd[i] = std::max(furtherEnd.value(i), v.verse);
            }
        }
    }
    // Lines dropped inside the passage go with the verse they were dropped in or after.
    for (const auto &[where, line] : std::as_const(lines.dropped)) {
        if (starts.isEmpty() || where < starts[0] || where >= body.size())
            continue;
        const qsizetype k = std::upper_bound(starts.begin(), starts.end(), where) - starts.begin() - 1;
        if (kept[k] >= 0)
            out.droppedInside << DroppedLine{kept[k], line};
    }
    // One line per run of verses, so a translation numbering a chapter further (NABRE's
    // Malachi 3:19-24) doesn't push the other warnings out of view.
    QStringList pastTheEnd;
    for (const VerseRange &run : runs(pastTheEndVerses)) {
        const int length = chapterLengths.value({run.book, run.startChapter});
        const bool one = run.startVerse == run.endVerse;
        pastTheEnd << QStringLiteral("%1 %2 past the end of %3 in the bundled Bible, which counts %4 verses. "
                                     "Check that this translation has %5.")
                          .arg(formatReference({run}), one ? QStringLiteral("is") : QStringLiteral("are"),
                               formatReference({VerseRange{run.book, run.startChapter, std::nullopt, run.startChapter,
                                                           std::nullopt}}))
                          .arg(length)
                          .arg(one ? QStringLiteral("it") : QStringLiteral("them"));
    }
    out.warnings = pastTheEnd + out.warnings;
    if (std::all_of(verses.begin(), verses.end(), [](const Verse &v) { return v.missing; }))
        out.mismatches << QStringLiteral("The pasted text has verse numbers but no verse text.");
    out.mismatches << twice;
    out.mismatches << absent(expected, out.passage.verses, chapterLengths, out.warnings);
    if (!outside.isEmpty()) {
        QString message = QStringLiteral("The pasted text has %1, which %2 doesn't include; it was left out.")
                              .arg(formatReference(runs(outside)), formatReference(expected));
        // One corrected reference, every range kept and in order, so following it loses none.
        if (!furtherEnd.isEmpty()) {
            QList<VerseRange> corrected = expected;
            QStringList chapters;
            for (auto it = furtherEnd.cbegin(); it != furtherEnd.cend(); ++it) {
                VerseRange &r = corrected[it.key()];
                chapters << QStringLiteral("%1 to verse %2")
                                .arg(formatReference({VerseRange{r.book, r.endChapter, std::nullopt, r.endChapter, std::nullopt}}))
                                .arg(it.value());
                r.startVerse = r.startVerse.value_or(1);
                r.endVerse = it.value();
            }
            message += QStringLiteral(" If this translation numbers %1, type the reference as %2.")
                           .arg(chapters.join(QStringLiteral(" and ")), formatReference(corrected));
        }
        out.mismatches << message;
    }
    return out;
}

ChapterLengths countChapters(VerseSource &source, const QString &translation, const QList<VerseRange> &ranges)
{
    ChapterLengths out;
    for (const VerseRange &r : ranges) {
        for (int chapter = r.startChapter; chapter <= r.endChapter; ++chapter) {
            if (out.contains({r.book, chapter}))
                continue;
            const PassageResult result =
                source.verses(translation, {VerseRange{r.book, chapter, std::nullopt, chapter, std::nullopt}});
            int last = 0;
            for (const Verse &v : result.passage.verses)
                last = std::max({last, v.verse, v.verseEnd});
            if (last > 0)
                out.insert({r.book, chapter}, last);
        }
    }
    return out;
}

} // namespace visualis

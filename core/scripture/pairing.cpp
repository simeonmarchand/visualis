#include "scripture/pairing.h"

#include <limits>
#include <utility>

namespace visualis {

namespace {

// Verses a translation numbers apart from most (spike finding 5): WEB has Romans 16:25-27,
// the closing doxology, at 14:24-26, and keeps 16:25 as an empty verse.
struct MovedVerses {
    const char *book;
    int chapter, verse;       // where the translation has them
    int toChapter, toVerse;   // where most translations have them
    int count;
};
constexpr MovedVerses kMovedVerses[] = {{"ROM", 14, 24, 16, 25, 3}};

bool covers(const VerseRange &r, int chapter, int verse)
{
    const bool fromStart = chapter > r.startChapter || (chapter == r.startChapter && verse >= r.startVerse.value_or(0));
    const bool toEnd = chapter < r.endChapter
        || (chapter == r.endChapter && verse <= r.endVerse.value_or(std::numeric_limits<int>::max()));
    return fromStart && toEnd;
}

// Returns the verses of `range` in `translation`. A range into the next chapter may start past
// the end of its first chapter in this translation. Revelation 12:18-13:1 does this in the KJV,
// which ends Revelation 12 at verse 17. This function then returns the verses after that end.
// Pairing shows the first chapter as gaps, and expansion warns when every translation does this.
// The source stops an end verse past a chapter's end (#340). Any other error, verse 0 among them,
// is the source's own, as it is when the source has none of the verses.
PassageResult versesOrGaps(VerseSource &source, const QString &translation, const VerseRange &range)
{
    const PassageResult exact = source.verses(translation, {range});
    if (exact.ok() || range.startChapter == range.endChapter || range.startVerse.value_or(1) < 1
        || range.endVerse.value_or(1) < 1)
        return exact;
    PassageResult open = source.verses(translation, {VerseRange{range.book, range.startChapter, std::nullopt,
                                                                range.endChapter, std::nullopt}});
    if (!open.ok())
        return exact;
    // As in the exact lookup, a psalm title comes with every chapter after the first. The first
    // chapter's title never comes, because the range starts past that chapter's end.
    open.passage.verses.removeIf([&](const Verse &v) {
        if (v.verse == 0)
            return v.chapter == range.startChapter;
        return !covers(range, v.chapter, v.verse) && !covers(range, v.chapter, v.verseEnd);
    });
    if (open.passage.verses.isEmpty())
        return exact;
    open.passage.ranges = {range};
    return open;
}

// The verses of one row of a pairing, as one: a gap when there are none, merged when the
// row spans verses another translation merges.
Verse cell(const QList<Verse> &verses, const QString &book, int chapter, int from, int to)
{
    if (verses.isEmpty())
        return Verse{book, chapter, from, to, false, {}, {}, from > 0};
    Verse out = verses[0];
    for (qsizetype i = 1; i < verses.size(); ++i) {
        const Verse &v = verses[i];
        out.verseEnd = qMax(out.verseEnd, v.verseEnd);
        for (auto [into, part] : {std::pair{&out.text, v.text}, std::pair{&out.markup, v.markup}}) {
            if (!part.isEmpty())
                *into += (into->isEmpty() ? QString() : QStringLiteral(" ")) + part;
        }
        out.missing = out.missing && v.missing;
    }
    return out;
}

} // namespace

PassageResult pairableVerses(VerseSource &source, const QString &translation, const VerseRange &range)
{
    for (const MovedVerses &m : kMovedVerses) {
        if (range.book != QLatin1String(m.book))
            continue;
        QList<int> wanted;   // the moved verses the range names, by their place in the move
        bool namesOldPlace = false;
        for (int k = 0; k < m.count; ++k) {
            if (covers(range, m.toChapter, m.toVerse + k))
                wanted << k;
            namesOldPlace = namesOldPlace || covers(range, m.chapter, m.verse + k);
        }
        if (wanted.isEmpty() && !namesOldPlace)
            continue;
        // A translation has moved them when it has text where they were moved from; only a
        // range near them costs this lookup.
        const PassageResult probe =
            source.verses(translation, {VerseRange{range.book, m.chapter, m.verse, m.chapter, m.verse}});
        if (!probe.ok() || probe.passage.verses.isEmpty() || probe.passage.verses[0].missing)
            continue;

        PassageResult out{Passage{translation, {range}, {}, probe.passage.fromApiBible}, {}};
        // The rest of the range, short of where the moved verses would be: the translation
        // has no verses there, or an empty one.
        VerseRange rest = range;
        if (rest.endChapter == m.toChapter && rest.endVerse.value_or(std::numeric_limits<int>::max()) >= m.toVerse)
            rest.endVerse = m.toVerse - 1;
        if (!(rest.startChapter == rest.endChapter && rest.startVerse.value_or(1) > rest.endVerse.value_or(0))) {
            PassageResult r = versesOrGaps(source, translation, rest);
            if (!r.ok())
                return r;
            r.passage.verses.removeIf([&](const Verse &v) {
                return v.chapter == m.chapter && v.verse >= m.verse && v.verse < m.verse + m.count;
            });
            out.passage.verses = r.passage.verses;
        }
        if (!wanted.isEmpty()) {
            PassageResult moved = source.verses(translation, {VerseRange{range.book, m.chapter, m.verse + wanted.first(),
                                                                         m.chapter, m.verse + wanted.last()}});
            if (!moved.ok())
                return moved;
            for (Verse v : moved.passage.verses) {
                v.chapter = m.toChapter;
                v.verse += m.toVerse - m.verse;
                v.verseEnd += m.toVerse - m.verse;
                out.passage.verses << v;
            }
        }
        if (out.passage.verses.isEmpty())
            out.error = QStringLiteral("%1 numbers %2 apart from most translations.").arg(translation, formatReference({range}));
        return out;
    }
    return versesOrGaps(source, translation, range);
}

QList<Passage> pairVerses(const QList<RangedVerses> &translations, const QList<VerseRange> &ranges)
{
    QList<Passage> out;
    for (const RangedVerses &t : translations)
        out << Passage{t.translation, ranges, {}};
    for (qsizetype r = 0; r < ranges.size(); ++r) {
        QList<qsizetype> next(translations.size(), 0);
        const auto head = [&](qsizetype t) -> const Verse * {
            const QList<Verse> &verses = translations[t].ranges[r];
            return next[t] < verses.size() ? &verses[next[t]] : nullptr;
        };
        for (;;) {
            const Verse *earliest = nullptr;
            for (qsizetype t = 0; t < translations.size(); ++t) {
                const Verse *v = head(t);
                if (v && (!earliest || std::pair{v->chapter, v->verse} < std::pair{earliest->chapter, earliest->verse}))
                    earliest = v;
            }
            if (!earliest)
                break;
            const int chapter = earliest->chapter, from = earliest->verse;
            int to = from;
            QList<QList<Verse>> cells(translations.size());
            for (bool grew = true; grew;) {
                grew = false;
                for (qsizetype t = 0; t < translations.size(); ++t) {
                    for (const Verse *v = head(t); v && v->chapter == chapter && v->verse <= to; v = head(t)) {
                        cells[t] << *v;
                        to = qMax(to, qMax(v->verse, v->verseEnd));
                        ++next[t];
                        grew = true;
                    }
                }
            }
            for (qsizetype t = 0; t < translations.size(); ++t)
                out[t].verses << cell(cells[t], ranges[r].book, chapter, from, to);
        }
    }
    return out;
}

} // namespace visualis

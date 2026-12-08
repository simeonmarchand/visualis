#include "scripture/pastedsource.h"

#include "scripture/itempassage.h"

#include <algorithm>
#include <limits>

namespace visualis {

namespace {

bool inRange(const Verse &v, const VerseRange &r)
{
    const auto at = [&](int chapter, int verse) { return std::pair{chapter, verse}; };
    return v.book == r.book && at(v.chapter, v.verse) >= at(r.startChapter, r.startVerse.value_or(0))
           && at(v.chapter, v.verse) <= at(r.endChapter, r.endVerse.value_or(std::numeric_limits<int>::max()));
}

} // namespace

QString countingTranslation(const QList<BundledTranslation> &bundled)
{
    for (const BundledTranslation &t : bundled)
        if (t.abbrev == QLatin1String("KJV"))
            return t.abbrev;
    return bundled.isEmpty() ? QString() : bundled.first().abbrev;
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

PastedSource::PastedSource(VerseSource &bundled, QJsonObject passage, QList<VerseRange> reference, QString countIn)
    : m_bundled(bundled), m_passage(std::move(passage)), m_reference(std::move(reference)), m_countIn(std::move(countIn))
{
}

PassageResult PastedSource::verses(const QString &translation, const QList<VerseRange> &ranges)
{
    const QString text = itempassage::pastedText(m_passage, translation);
    if (text.isEmpty())
        return m_bundled.verses(translation, ranges);

    const QString key = translation.toUpper();
    auto parsed = m_parsed.constFind(key);
    if (parsed == m_parsed.cend()) {
        if (!m_lengths)
            m_lengths = countChapters(m_bundled, m_countIn, m_reference);
        const PastedPassage read = parsePastedPassage(text, m_reference, *m_lengths);
        PassageResult result{read.passage, {}};
        if (!read.ok()) {
            const QStringList why = read.mismatches.isEmpty() ? QStringList{QStringLiteral("it has no verses")}
                                                              : read.mismatches;
            result.error = QStringLiteral("The pasted %1 text doesn't match %2: %3")
                               .arg(key, formatReference(m_reference), why.join(QLatin1Char(' ')));
        }
        parsed = m_parsed.insert(key, result);
    }
    if (!parsed->ok())
        return {Passage{translation, ranges, {}}, parsed->error};

    PassageResult out{Passage{translation, ranges, {}}, {}};
    for (const Verse &v : parsed->passage.verses)
        if (std::any_of(ranges.cbegin(), ranges.cend(), [&](const VerseRange &r) { return inRange(v, r); }))
            out.passage.verses << v;
    if (out.passage.verses.isEmpty())
        out.error = QStringLiteral("The pasted %1 text doesn't have %2.").arg(key, formatReference(ranges));
    return out;
}

} // namespace visualis

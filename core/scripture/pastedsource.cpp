#include "scripture/pastedsource.h"

#include "scripture/expansion.h"
#include "scripture/itempassage.h"

#include <QMap>

#include <limits>
#include <tuple>
#include <utility>

namespace visualis {

namespace {

bool inRange(const Verse &v, const VerseRange &r)
{
    const auto at = [&](int chapter, int verse) { return std::pair{chapter, verse}; };
    return v.book == r.book && at(v.chapter, v.verse) >= at(r.startChapter, r.startVerse.value_or(0))
           && at(v.chapter, v.verse) <= at(r.endChapter, r.endVerse.value_or(std::numeric_limits<int>::max()));
}

} // namespace

PastedSource::PastedSource(VerseSource &bundled, const ServiceItem &reading, QString countIn)
    : m_bundled(bundled), m_reading(reading), m_countIn(std::move(countIn))
{
}

PassageResult PastedSource::verses(const QString &translation, const QList<VerseRange> &ranges)
{
    const QString text = itempassage::pastedText(m_reading.passage, translation);
    if (text.isEmpty())
        return m_bundled.verses(translation, ranges);

    const QString key = translation.toUpper();
    // Verse numbers alone can't tell John 3:16 from John 4:16, so text pasted for other verses
    // never shows (#210).
    if (!itempassage::pastedFits(m_reading.passage, translation, readingReference(m_reading)))
        return {Passage{translation, ranges, {}},
                QStringLiteral("The pasted %1 text is for %2, not %3. Paste it again for this reading.")
                    .arg(key, shownReference(itempassage::pastedFor(m_reading.passage, translation)),
                         shownReference(readingReference(m_reading)))};
    auto parsed = m_parsed.constFind(key);
    if (parsed == m_parsed.cend()) {
        if (!m_reference) {
            m_reference = parseReference(readingReference(m_reading)).ranges;
            m_lengths = countChapters(m_bundled, m_countIn, *m_reference);
        }
        const PastedPassage read = parsePastedPassage(text, *m_reference, m_lengths);
        // A paste of overlapping ranges can have a verse twice (#307). Keep the first copy of each
        // verse, in order within its book. Each range below then lists its verses once, in Bible order.
        QMap<std::tuple<QString, int, int>, Verse> firstCopies;
        for (const Verse &v : read.passage.verses)
            if (!firstCopies.contains({v.book, v.chapter, v.verse}))
                firstCopies.insert({v.book, v.chapter, v.verse}, v);
        PassageResult result{read.passage, {}};
        result.passage.verses = firstCopies.values();
        if (!read.ok()) {
            const QStringList why = read.mismatches.isEmpty() ? QStringList{QStringLiteral("it has no verses")}
                                                              : read.mismatches;
            result.error = QStringLiteral("The pasted %1 text doesn't match %2: %3")
                               .arg(key, formatReference(*m_reference), why.join(QLatin1Char(' ')));
        }
        parsed = m_parsed.insert(key, result);
    }
    if (!parsed->ok())
        return {Passage{translation, ranges, {}}, parsed->error};

    // Returns the verses range by range, as the bundled Bibles do, so a verse that two ranges name
    // appears twice.
    PassageResult out{Passage{translation, ranges, {}}, {}};
    for (const VerseRange &r : ranges)
        for (const Verse &v : parsed->passage.verses)
            if (inRange(v, r))
                out.passage.verses << v;
    if (out.passage.verses.isEmpty())
        out.error = QStringLiteral("The pasted %1 text doesn't have %2.").arg(key, formatReference(ranges));
    return out;
}

} // namespace visualis

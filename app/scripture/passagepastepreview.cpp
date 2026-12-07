#include "passagepastepreview.h"

#include "biblelibrary.h"
#include "scripture/bundledsource.h"

#include <QFileInfo>
#include <QSet>

using namespace visualis;

namespace {

bool sameResult(const PastedPassage &a, const PastedPassage &b)
{
    return a.passage.verses == b.passage.verses && a.passage.ranges == b.passage.ranges && a.warnings == b.warnings
           && a.mismatches == b.mismatches && a.droppedInside == b.droppedInside;
}

} // namespace

PassagePastePreview::PassagePastePreview(QObject *parent)
    : QObject(parent)
    , m_biblesPath(BibleLibrary::bundledPath())
{
    countChapters();
    parse();
}

void PassagePastePreview::setReference(const QString &reference)
{
    if (reference == m_reference)
        return;
    m_reference = reference;
    emit referenceChanged();
    countChapters();
    parse();
}

void PassagePastePreview::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    emit textChanged();
    parse();
}

void PassagePastePreview::setBiblesPath(const QString &path)
{
    if (path == m_biblesPath)
        return;
    m_biblesPath = path;
    emit biblesPathChanged();
    countChapters();
    parse();
}

// Reads the reference, and counts the verses of each chapter it touches, in the bundled KJV
// (or the first bundled translation): a whole chapter is checked to that end, and a verse
// past it under a typed end is warned about. Done when the reference changes, not per keystroke.
void PassagePastePreview::countChapters()
{
    const ParsedReference parsed = parseReference(m_reference);
    m_ranges = parsed.ranges;
    m_referenceError = m_reference.trimmed().isEmpty() ? QString() : parsed.error;
    m_lengths.clear();

    QList<VerseRange> open;
    for (const VerseRange &r : std::as_const(m_ranges))
        for (int ch = r.startChapter; ch <= r.endChapter; ++ch)
            open << VerseRange{r.book, ch, std::nullopt, ch, std::nullopt};
    if (open.isEmpty() || !QFileInfo::exists(m_biblesPath))
        return;
    BundledSource bundled(m_biblesPath);
    const QList<BundledTranslation> translations = bundled.translations();
    if (translations.isEmpty())
        return;
    QString abbrev = translations.first().abbrev;
    for (const BundledTranslation &t : translations)
        if (t.abbrev == QLatin1String("KJV"))
            abbrev = t.abbrev;
    for (const VerseRange &chapter : std::as_const(open)) {
        const PassageResult result = bundled.verses(abbrev, {chapter});
        int last = 0;
        for (const Verse &v : result.passage.verses)
            last = std::max({last, v.verse, v.verseEnd});
        if (last > 0)
            m_lengths.insert({chapter.book, chapter.startChapter}, last);
    }
}

void PassagePastePreview::parse()
{
    // A blank reference goes to the parser, which says there's nothing to match against.
    PastedPassage parsed;
    if (!m_referenceError.isEmpty())
        parsed.mismatches << QStringLiteral("The reference can't be read: %1.").arg(m_referenceError);
    else if (m_ranges.isEmpty() || !m_text.trimmed().isEmpty())
        parsed = parsePastedPassage(m_text, m_ranges, m_lengths);
    if (sameResult(parsed, m_parsed))
        return;
    m_parsed = parsed;
    emit resultChanged();
}

QVariantList PassagePastePreview::verses() const
{
    QSet<std::pair<QString, int>> chapters;
    for (const Verse &v : m_parsed.passage.verses)
        chapters.insert({v.book, v.chapter});
    QVariantList out;
    for (qsizetype i = 0; i < m_parsed.passage.verses.size(); ++i) {
        const Verse &v = m_parsed.passage.verses[i];
        const QString label = chapters.size() > 1 ? QStringLiteral("%1:%2").arg(v.chapter).arg(v.verse)
                                                  : QString::number(v.verse);
        QStringList dropped;
        for (const DroppedLine &d : m_parsed.droppedInside)
            if (d.verse == i)
                dropped << d.line;
        out << QVariantMap{{"label", label},
                           {"text", v.text},
                           {"missing", v.missing},
                           {"paragraph", v.paragraph},
                           {"dropped", dropped}};
    }
    return out;
}

QVariantMap PassagePastePreview::passage() const
{
    QVariantList verses;
    for (const Verse &v : m_parsed.passage.verses)
        verses << QVariantMap{{"book", v.book},         {"chapter", v.chapter},     {"verse", v.verse},
                              {"text", v.text},         {"markup", v.markup},       {"paragraph", v.paragraph},
                              {"missing", v.missing}};
    return {{"reference", formatReference(m_parsed.passage.ranges)}, {"text", m_text}, {"verses", verses}};
}

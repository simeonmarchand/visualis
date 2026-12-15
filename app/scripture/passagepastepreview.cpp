#include "passagepastepreview.h"

#include "biblelibrary.h"
#include "scripture/bundledsource.h"
#include "scripture/reference.h"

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
    countChapters(parsedAgainst());
    parse();
}

void PassagePastePreview::setReference(const QString &reference)
{
    if (reference == m_reference)
        return;
    m_reference = reference;
    emit referenceChanged();
    reparse();
}

void PassagePastePreview::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    emit textChanged();
    reparse();
}

void PassagePastePreview::setStoredText(const QString &text)
{
    if (text == m_storedText)
        return;
    m_storedText = text;
    emit storedTextChanged();
    reparse();
}

void PassagePastePreview::setStoredFor(const QString &reference)
{
    if (reference == m_storedFor)
        return;
    m_storedFor = reference;
    emit storedForChanged();
    reparse();
}

void PassagePastePreview::setBiblesPath(const QString &path)
{
    if (path == m_biblesPath)
        return;
    m_biblesPath = path;
    emit biblesPathChanged();
    countChapters(parsedAgainst());
    parse();
}

// The reference the text is parsed against. It is storedFor while the text is the stored text
// and storedFor still names the reading's verses. Otherwise it is the reading's reference. A
// re-import while the dialog is open may change the reference to name other verses. The text
// would then be saved for those verses.
QString PassagePastePreview::parsedAgainst() const
{
    const bool stored =
        !m_storedText.isEmpty() && m_text == m_storedText && sameVerses(m_storedFor, m_reference);
    return stored ? m_storedFor : m_reference;
}

void PassagePastePreview::reparse()
{
    const QString against = parsedAgainst();
    if (against != m_against)
        countChapters(against);
    parse();
}

// Parses the reference the text is parsed against, and counts the verses of each chapter it
// touches in the bundled KJV, or in the first bundled translation if the KJV is missing. The
// preview checks a whole chapter up to its last verse. It warns about a verse past that last
// verse in a range with a typed end. This runs when that reference changes, which happens when
// the reading's reference changes and when the user first edits the stored text or undoes the
// edit. It doesn't run on each keystroke.
void PassagePastePreview::countChapters(const QString &against)
{
    m_against = against;
    const ParsedReference parsed = parseReference(m_against);
    m_ranges = parsed.ranges;
    m_referenceError = m_against.trimmed().isEmpty() ? QString() : parsed.error;
    m_lengths.clear();
    if (m_ranges.isEmpty() || !QFileInfo::exists(m_biblesPath))
        return;
    BundledSource bundled(m_biblesPath);
    m_lengths = visualis::countChapters(bundled, bundled.countingTranslation(), m_ranges);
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

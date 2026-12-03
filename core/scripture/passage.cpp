#include "scripture/passage.h"

#include <QStringList>

#include <optional>

namespace visualis {

QString verseId(const Verse &verse)
{
    return QStringLiteral("%1.%2.%3").arg(verse.book).arg(verse.chapter).arg(verse.verse);
}

BudgetTextMeasure::BudgetTextMeasure(int charsPerLine, int lines, double size)
    : m_charsPerLine(charsPerLine), m_lines(lines), m_size(size)
{
}

bool BudgetTextMeasure::fits(const QString &text, double size) const
{
    if (size <= 0)
        return false;
    // The epsilon keeps 20 * 0.1 / 0.1 from landing just under 20.
    const double scale = m_size / size;
    const int width = int(m_charsPerLine * scale + 1e-9);
    const int lines = int(m_lines * scale + 1e-9);

    int used = 0;
    int lineLength = 0;
    for (const QString &word : text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (word.size() > width)
            return false;
        if (lineLength > 0 && lineLength + 1 + word.size() <= width) {
            lineLength += 1 + word.size();
        } else {
            ++used;
            lineLength = word.size();
        }
    }
    return used <= lines;
}

namespace {

// "16", "19–27" for a merged verse, and nothing for a psalm title.
QString verseNumber(const Verse &verse)
{
    if (verse.verse == 0)
        return {};
    if (verse.verseEnd > verse.verse)
        return QStringLiteral("%1–%2").arg(verse.verse).arg(verse.verseEnd);
    return QString::number(verse.verse);
}

// A verse, or part of one, as a slide shows it: "16 For God so loved…".
QString shown(const QString &number, const QString &text)
{
    if (number.isEmpty())
        return text;
    if (text.isEmpty())
        return number;
    return number + QLatin1Char(' ') + text;
}

QList<SlideVerse> withVerse(QList<SlideVerse> verses, const SlideVerse &verse)
{
    verses << verse;
    return verses;
}

class Splitter
{
public:
    Splitter(const Passage &passage, const TextMeasure &measure, const SplitOptions &options)
        : m_passage(passage), m_measure(measure), m_options(options)
    {
    }

    QList<PassageSlide> split();

private:
    // Where a verse too long for minSize is cut, finest last.
    enum class Cut { Sentence, Clause, Word };

    // A missing verse keeps its number with verse numbers off: it's all the verse shows.
    QString number(int index) const
    {
        const Verse &verse = m_passage.verses[index];
        return m_options.verseNumbers || verse.missing ? verseNumber(verse) : QString();
    }
    QString text(const QList<SlideVerse> &verses) const;
    bool fits(const QList<SlideVerse> &verses, double size) const { return m_measure.fits(text(verses), size); }
    std::optional<SlideBreak> breakBefore(int index) const;
    bool startsParagraph(const SlideVerse &verse) const;

    QStringList splitVerse(int index, const QString &text, Cut cut, bool first) const;
    static QStringList pieces(const QString &text, Cut cut);

    void flush();

    const Passage &m_passage;
    const TextMeasure &m_measure;
    const SplitOptions &m_options;
    QList<PassageSlide> m_slides;
    QList<SlideVerse> m_current;   // the slide being filled
};

QString Splitter::text(const QList<SlideVerse> &verses) const
{
    QStringList shownVerses;
    for (const SlideVerse &verse : verses) {
        const QString s = shown(verse.continued ? QString() : number(verse.index), verse.text);
        if (!s.isEmpty())
            shownVerses << s;
    }
    return shownVerses.join(QLatin1Char(' '));
}

std::optional<SlideBreak> Splitter::breakBefore(int index) const
{
    const auto it = m_options.breaks.constFind(verseId(m_passage.verses[index]));
    if (it == m_options.breaks.cend())
        return std::nullopt;
    return *it;
}

bool Splitter::startsParagraph(const SlideVerse &verse) const
{
    return !verse.continued && m_passage.verses[verse.index].paragraph
        && breakBefore(verse.index) != SlideBreak::NotBefore;
}

void Splitter::flush()
{
    if (m_current.isEmpty())
        return;
    m_slides << PassageSlide{m_current, text(m_current)};
    m_current.clear();
}

QList<PassageSlide> Splitter::split()
{
    for (int i = 0; i < m_passage.verses.size(); ++i) {
        const Verse &verse = m_passage.verses[i];
        const SlideVerse whole{i, verse.missing ? QString() : verse.text, false};
        const std::optional<SlideBreak> operatorBreak = breakBefore(i);

        if (operatorBreak == SlideBreak::Before)
            flush();
        if (!m_current.isEmpty() && !fits(withVerse(m_current, whole), m_options.maxSize)) {
            const bool keep = operatorBreak == SlideBreak::NotBefore && fits(withVerse(m_current, whole), m_options.minSize);
            if (!keep) {
                // A paragraph that would start on the full slide's last line starts the next
                // one, if it can share it with this verse rather than get a slide of its own.
                std::optional<SlideVerse> moved;
                if (m_current.size() > 1 && startsParagraph(m_current.last())
                    && fits({m_current.last(), whole}, m_options.maxSize))
                    moved = m_current.takeLast();
                flush();
                if (moved)
                    m_current << *moved;
            }
        }

        // A verse with no text (a missing one) has nothing to cut, however small the frame.
        if (m_current.isEmpty() && !whole.text.isEmpty() && !fits({whole}, m_options.minSize)) {
            // Every part but the last fills a slide; the last can share one with what follows.
            const QStringList parts = splitVerse(i, whole.text, Cut::Sentence, true);
            for (int part = 0; part < parts.size(); ++part) {
                flush();
                m_current << SlideVerse{i, parts[part], part > 0};
            }
            continue;
        }
        m_current << whole;
    }
    flush();
    return m_slides;
}

// Cuts `text` into pieces after sentence or clause punctuation (and any closing quotes or
// brackets), or between words. Joined with spaces, the pieces read as the text did.
QStringList Splitter::pieces(const QString &text, Cut cut)
{
    if (cut == Cut::Word)
        return text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);

    const QString stops = cut == Cut::Sentence ? QStringLiteral(".?!") : QStringLiteral(";:,");
    const QString closers = QStringLiteral("\"'”’)]");
    QStringList result;
    qsizetype start = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (!stops.contains(text[i]))
            continue;
        qsizetype end = i + 1;
        while (end < text.size() && closers.contains(text[end]))
            ++end;
        if (end < text.size() && text[end].isSpace()) {
            result << text.mid(start, end - start).trimmed();
            start = end;
            i = end;
        }
    }
    result << text.mid(start).trimmed();
    result.removeAll(QString());
    return result;
}

// Parts of a verse that each fit at maxSize where they can. A piece too long even at minSize
// is cut finer; a word is never cut. `first` is whether the first part carries the number.
QStringList Splitter::splitVerse(int index, const QString &text, Cut cut, bool first) const
{
    const auto partFits = [&](const QString &part, bool numbered, double size) {
        return m_measure.fits(shown(numbered ? number(index) : QString(), part), size);
    };

    QStringList parts;
    QString current;
    for (const QString &piece : pieces(text, cut)) {
        const bool numbered = first && parts.isEmpty();
        const QString joined = current.isEmpty() ? piece : current + QLatin1Char(' ') + piece;
        if (partFits(joined, numbered, m_options.maxSize)) {
            current = joined;
            continue;
        }
        if (!current.isEmpty()) {
            parts << current;
            current.clear();
        }
        const bool pieceNumbered = first && parts.isEmpty();
        if (cut != Cut::Word && !partFits(piece, pieceNumbered, m_options.minSize))
            parts << splitVerse(index, piece, cut == Cut::Sentence ? Cut::Clause : Cut::Word, pieceNumbered);
        else
            current = piece;
    }
    if (!current.isEmpty())
        parts << current;
    return parts;
}

} // namespace

QList<PassageSlide> splitPassage(const Passage &passage, const TextMeasure &measure, const SplitOptions &options)
{
    return Splitter(passage, measure, options).split();
}

} // namespace visualis

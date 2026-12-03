#pragma once

#include "scripture/reference.h"
#include "template/template.h"

#include <QHash>
#include <QList>
#include <QString>

// Passages and splitting them into slides (Phase 4 spec, section 4).
namespace visualis {

struct Verse {
    QString book;           // the book's code: "JHN"
    int chapter = 0;
    int verse = 0;          // 0 is a psalm title
    int verseEnd = 0;       // greater than `verse` for a merged verse ("19–27"); else equal
    bool paragraph = false; // a new paragraph starts at this verse
    QString text;           // plain
    QString markup;         // with <wj> <i> <sc> <br>, as the Bible data has it
    bool missing = false;   // the translation leaves it out (Acts 8:37 in WEB): no text

    bool operator==(const Verse &) const = default;
};

struct Passage {
    QString translation;    // "KJV"
    QList<VerseRange> ranges;
    QList<Verse> verses;

    bool operator==(const Passage &) const = default;
};

// A verse's id, the same in every translation: "JHN.3.16". Moved slide breaks key by it.
QString verseId(const Verse &verse);

// How big text can be in a template region's frame. Core links only Qt Core, so the app
// measures with QTextLayout (app/scripture/layouttextmeasure.h) and tests with a budget.
class TextMeasure
{
public:
    virtual ~TextMeasure() = default;
    // Whether `text` fits the frame at `size`, a fraction of the output's height as
    // RegionStyle::maxSize is.
    virtual bool fits(const QString &text, double size) const = 0;
};

// A frame that holds `lines` lines of `charsPerLine` characters at `size`, and more of both
// at smaller sizes (twice as many at half the size). Words wrap as on the output.
class BudgetTextMeasure : public TextMeasure
{
public:
    BudgetTextMeasure(int charsPerLine, int lines, double size);
    bool fits(const QString &text, double size) const override;

private:
    int m_charsPerLine;
    int m_lines;
    double m_size;
};

// A slide break the operator moved in Reflow mode, keyed by the verse id it sits before.
// Moving a break from before verse 18 to before verse 20 is {18: NotBefore, 20: Before}.
enum class SlideBreak { Before, NotBefore };

struct SplitOptions {
    double maxSize = RegionStyle{}.maxSize;   // the region's, as RegionStyle has them
    double minSize = RegionStyle{}.minSize;
    bool verseNumbers = true;                 // inline before each verse; a template option
    QHash<QString, SlideBreak> breaks;        // by verseId
};

// One verse, or the part of a long verse, on a slide.
struct SlideVerse {
    int index = 0;           // into Passage::verses
    QString text;            // the verse's text, or this slide's part of it; empty when missing
    bool continued = false;  // a later part of a verse split across slides: drawn without its number

    bool operator==(const SlideVerse &) const = default;
};

struct PassageSlide {
    QList<SlideVerse> verses;
    QString text;            // as measured: "16 For God so loved… 17 For God sent…"

    bool operator==(const PassageSlide &) const = default;
};

// Splits a passage into slides:
//  - Each slide gets the whole verses that fit at maxSize. When the verse that would end a
//    full slide starts a paragraph, it starts the next slide instead.
//  - A verse that doesn't fit at maxSize alone gets a slide of its own. One that doesn't fit
//    even at minSize splits at sentence punctuation, then at ; : and , (then between words),
//    into parts that each fit at maxSize where they can.
//  - A missing verse shows as its number with nothing after it.
//  - The operator's breaks win: Before always starts a slide; NotBefore keeps the verse on
//    the slide before as long as that slide still fits at minSize.
QList<PassageSlide> splitPassage(const Passage &passage, const TextMeasure &measure,
                                 const SplitOptions &options = {});

} // namespace visualis

#pragma once

#include "scripture/versesource.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <utility>

// Pasted passages (Phase 4 spec, section 7): text copied from Bible Gateway, YouVersion, a
// publisher's site or Planning Center notes, for a translation the app can't look up.
namespace visualis {

// How many verses each chapter has, by book code and chapter: {("PSA", 23), 6}. English
// translations number verses alike (spike P5, finding 5), so a bundled one's count serves.
using ChapterLengths = QHash<std::pair<QString, int>, int>;

// A line dropped from inside the passage, such as a heading or a "Selah", shown with the
// verse it was dropped in or after.
struct DroppedLine {
    int verse = 0;   // index into Passage::verses
    QString line;

    bool operator==(const DroppedLine &) const = default;
};

struct PastedPassage {
    Passage passage;          // the verses found, in order; `translation` is left for the caller
    QStringList warnings;     // what was dropped or left empty, one line each, for the operator
    QStringList mismatches;   // where the verse numbers don't match the reference
    QList<DroppedLine> droppedInside;   // also among the warnings

    // Verses were found and they're the ones the reference names.
    bool ok() const { return mismatches.isEmpty() && !passage.verses.isEmpty(); }
};

// Reads pasted scripture against the reading's reference (`expected`, from parseReference).
//  - A number is a verse number only where the reference expects one: the next verse (or up
//    to three on, at the start of a line or after a sentence's end), the next range's first
//    verse, or verse 1 of the next chapter. Bible Gateway's chapter number in place of
//    verse 1 counts as verse 1 unless a verse number one greater comes before any 2. Any
//    other number is text, and so is an ordinal ("2nd").
//  - "16 ", "16For", "[16] ", "28. " and superscript digits ("²⁸") all mark verses. A
//    superscript digit touching a word ("flesh¹") is a footnote mark.
//  - Dropped, each with a warning: text before the first verse (titles, psalm titles),
//    headings between verses, footnote letters "[a]", cross-reference letters "(A)",
//    footnote symbols (†, ‡), footnote and cross-reference sections (up to the next
//    reference or verse), reference lines ("John 3:16-18 KJV", with a trailing reference
//    after a quote), links, copyright and credit lines, chapter labels, and "Read full
//    chapter". Lines dropped between verses are also in droppedInside.
//  - A blank line before a verse starts a paragraph; a line break inside a verse is a
//    poetry break (<br> in markup). A verse with no text left is missing.
//  - Mismatches, never guessed at: verses outside the reference (left out), verses the
//    reference names but the paste lacks (to the end of a whole chapter, with
//    `chapterLengths`, suggesting a typed range when the paste ends early), a verse number
//    that comes twice, and a paste cut short inside the passage. One verse past the counted
//    end of a whole chapter is kept, warned about first. A chapter the paste numbers further,
//    every verse there, is told to type the range. A typed end keeps the pasted verses up to
//    it, even past the count. Past the count, the paste needs to reach only the count (#340).
//    If the start is past the count, the paste needs to reach only the start.
//    A one-verse reference takes text with no verse number as that verse.
PastedPassage parsePastedPassage(const QString &text, const QList<VerseRange> &expected,
                                 const ChapterLengths &chapterLengths = {});

// How many verses each chapter `ranges` touches has in `translation`, as `source` numbers
// them: the chapter lengths parsePastedPassage checks a whole chapter's end against. A
// chapter the source hasn't got isn't counted.
ChapterLengths countChapters(VerseSource &source, const QString &translation, const QList<VerseRange> &ranges);

} // namespace visualis

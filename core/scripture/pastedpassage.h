#pragma once

#include "scripture/versesource.h"

#include <QList>
#include <QString>
#include <QStringList>

// Pasted passages (Phase 4 spec, section 7): text copied from Bible Gateway, YouVersion, a
// publisher's site or Planning Center notes, for a translation the app can't look up.
namespace visualis {

struct PastedPassage {
    Passage passage;          // the verses found, in order; `translation` is left for the caller
    QStringList warnings;     // what was dropped or left empty, one line each, for the operator
    QStringList mismatches;   // where the verse numbers don't match the reference

    // Verses were found and they're the ones the reference names.
    bool ok() const { return mismatches.isEmpty() && !passage.verses.isEmpty(); }
};

// Reads pasted scripture against the reading's reference (`expected`, from parseReference).
//  - A number is a verse number only where the reference expects one: the next verse (or up
//    to three on, at the start of a line or after punctuation), the next range's first
//    verse, or verse 1 of the next chapter. Bible Gateway's chapter number in place of
//    verse 1 counts as verse 1. Any other number is text.
//  - "16 ", "16For", "[16] ", "28. " and superscript digits ("²⁸") all mark verses.
//  - Dropped, each with a warning: text before the first verse (titles, psalm titles),
//    headings between verses, footnote letters "[a]", cross-reference letters "(A)",
//    footnote symbols (†, ‡), footnote and cross-reference sections, reference lines
//    ("John 3:16-18 KJV", with a trailing reference after a quote), links, copyright and
//    credit lines, chapter labels, and "Read full chapter".
//  - A blank line before a verse starts a paragraph; a line break inside a verse is a
//    poetry break (<br> in markup). A verse with no text left is missing.
//  - Verses outside the reference are left out, and they and any verse the reference names
//    but the paste lacks are mismatches, never guessed at. A one-verse reference takes text
//    with no verse number as that verse.
PastedPassage parsePastedPassage(const QString &text, const QList<VerseRange> &expected);

} // namespace visualis

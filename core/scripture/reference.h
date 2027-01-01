#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace visualis {

// A scripture reference found in some text, such as a Planning Center item title (P3
// finding 6). This only *recognizes* a reference; parsing it into verse ranges and looking
// the verses up is for parseReference and the translation.
struct ScriptureMention {
    QString reference;   // as written, from the book name to the last number: "Acts 2:38"
    QString book;        // the book's full name: "Acts", "1 Corinthians"
    int start = -1;      // where `reference` starts in the text
};

// Finds the first scripture reference in `text`, or nothing. Books are the 66-book canon,
// by full name or a common abbreviation ("1 Cor", "Jn", "Ps"), with a chapter the book has.
//  - A text that is only a reference may name just chapters: "Psalm 23", "Jude 3".
//  - Inside longer text, only chapter:verse counts ("Scripture Reading: Acts 2:38"), and the
//    book must be written with at least three letters, so "Psalm 23 Choir" or "Service is
//    10:30" aren't taken for references. A time ("Mark 10:30 am") isn't one either.
std::optional<ScriptureMention> findScriptureReference(const QString &text);

// A run of verses in one book. Both verses are set, or neither for whole chapters. Whether the
// chapters and verses exist depends on the translation, so the parser doesn't check that.
struct VerseRange {
    QString book;   // the book's code: "JHN"
    int startChapter = 0;
    std::optional<int> startVerse;
    int endChapter = 0;
    std::optional<int> endVerse;

    bool operator==(const VerseRange &) const = default;
};

struct ParsedReference {
    QList<VerseRange> ranges;
    QString error;   // for the operator: "'Ju' could be Judges or Jude"; empty when it parsed

    bool ok() const { return error.isEmpty(); }
};

// Parses what an operator types: "Rom 8:28-39", "1 Cor 13:4-7; 14:1", "John 3:16-4:2".
//  - After a comma a bare number is a verse ("John 3:16, 18"), unless the part before named
//    only chapters ("Ps 23, 24"). After a semicolon it's a chapter ("John 3:16; 4").
//  - In a one-chapter book, "Jude 3" is verse 3, and "Jude 1" or "Jude" is the whole book. A "1"
//    followed by more verses of the book is verse 1: "Jude 1, 2", "Jude 1; 3-5".
//  - An abbreviation that fits more than one book is an error that names them.
//  - Verse letters ("16a") are accepted and dropped: slides show whole verses.
ParsedReference parseReference(const QString &text);

// The display form: "Romans 8:28–39", "Psalm 23", "Jude 3–5", ranges joined by "; ".
QString formatReference(const QList<VerseRange> &ranges);

// What an operator typed, read as a reference (#206): trimmed, parsed and in display form, or
// why it can't be. Nothing typed is an error too.
struct ReadReference {
    QString written;   // trimmed
    QList<VerseRange> ranges;
    QString display;   // formatReference(ranges); empty when it can't be read
    QString error;     // for the operator; empty when it reads

    bool ok() const { return error.isEmpty(); }
};
ReadReference readReference(const QString &text);

// A reference with the translation typed after it (#637), such as "John 3:16 BSB" or "john 3:16 (bsb)".
struct TranslatedReference {
    ReadReference read;    // without the translation
    QString translation;   // as `translations` has it; empty when none was typed
};
// Removes one of `translations` (abbreviations, in any case) from the end of `text`, but only when `text` can't be
// read with it and can be read without it. Otherwise this is readReference(text), so an unknown abbreviation is still
// an error.
TranslatedReference readReference(const QString &text, const QStringList &translations);

// Whether two references name the same verses in the same order. How they're written doesn't
// matter, so "John 3:16-18", "Jn 3:16–18", and "Jn 3:16, 17, 18" are the same. A range that
// starts inside the one before it, or right after it, joins it: "John 3:16–18; 3:17–20" is
// "John 3:16–20". After a whole chapter, right after means verse 1 of the next chapter; after a
// verse, the next verse in its chapter, since where a chapter ends depends on the translation.
// A reference the parser can't read is never the same as anything.
bool sameVerses(const QString &a, const QString &b);

// A reference for the operator to read: its display form ("Romans 8:28–39" for
// "rom 8:28-39"), or as written when it can't be read.
QString shownReference(const QString &reference);

} // namespace visualis

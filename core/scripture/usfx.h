#pragma once

#include <QList>
#include <QString>

#include <atomic>
#include <limits>

class QIODevice;

namespace visualis {

// One verse row as a USFX Bible gives it (spike P5, spikes/scripture/import_usfx.py).
struct UsfxVerse {
    QString book;        // USFX/Paratext code: "JHN"
    int chapter = 0;
    int verse = 0;       // 0 is a psalm title (finding 6)
    int verseEnd = 0;    // greater than `verse` for merged verses (finding 4)
    bool paragraph = false;   // a paragraph starts at this verse
    QString text;        // plain; empty for a verse the translation leaves out (finding 3)
    QString markup;      // the text with <wj> <i> <sc> <br>, everything else escaped (finding 7)

    bool operator==(const UsfxVerse &) const = default;
};

struct UsfxImport {
    QList<UsfxVerse> verses;   // in the file's order
    int droppedPieces = 0;     // pieces of text outside any verse or title, such as introductions
    QString error;             // why the file couldn't be read; empty when it was

    bool ok() const { return error.isEmpty(); }
};

struct UsfxOptions {
    bool canonOnly = false;   // skips every book outside the 66-book canon, such as a preface or Tobit
    // A file that passes one of these limits gives an error. Verses that the translation leaves out also count.
    int maxVerses = std::numeric_limits<int>::max();
    int maxVerseLength = std::numeric_limits<int>::max() / 16;
    const std::atomic_bool *stop = nullptr;   // once true, the import ends with an error
};

// Reads a USFX Bible as eBible.org publishes it. A verse's text runs from <v id="N"/> to <ve/>,
// across paragraph and poetry elements. Footnotes, cross-references and headings are dropped;
// psalm titles (<d>) become verse 0. A merged verse (<v id="19-27"/>) is one row, and a verse in
// lettered parts ("5a", "5b") is joined into one. A malformed file, or one that declares a DTD,
// gives an error and no verses.
UsfxImport importUsfx(QIODevice &in, const UsfxOptions &options = {});

} // namespace visualis

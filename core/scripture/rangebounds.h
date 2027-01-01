#pragma once

#include "scripture/reference.h"

#include <QString>

#include <functional>

namespace visualis {

// What a translation has, for resolveRange.
struct BookSizes {
    std::function<int(const QString &book)> lastChapter;               // 0 when it doesn't have the book
    std::function<int(const QString &book, int chapter)> lastVerse;   // 0 when it doesn't have the chapter
};

// The first and last verse of a range, by the rules every VerseSource has for the verses of a translation: a start
// verse has to be in its chapter, an end verse past the chapter's end stops at its last verse (#340), a merged verse
// comes when any verse in it is in range, and a psalm title (verse 0) comes when verse 1 is.
struct RangeBounds {
    int startVerse = 0;   // in the first chapter: verses that end at it or later
    int endVerse = 0;     // in the last chapter: verses that start at it or earlier
    QString error;        // for the operator: "John 3 has 36 verses in KJV, not 40"; empty when the range is there

    bool ok() const { return error.isEmpty(); }
};
RangeBounds resolveRange(const VerseRange &range, const QString &translation, const BookSizes &sizes);

} // namespace visualis

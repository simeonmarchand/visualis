#pragma once

#include "scripture/reference.h"

#include <QString>

#include <functional>

namespace visualis {

// The chapters and verses that a translation has, for resolveRange.
struct BookSizes {
    std::function<int(const QString &book)> lastChapter;               // 0 when it doesn't have the book
    std::function<int(const QString &book, int chapter)> lastVerse;   // 0 when it doesn't have the chapter
};

// The first and last verse of a range, by the rules that every VerseSource follows. The start verse must be in its
// chapter. An end verse past the chapter's end becomes the chapter's last verse (#340). A merged verse is included
// when any verse in it is in the range. A psalm title (verse 0) is included when verse 1 is.
struct RangeBounds {
    int startVerse = 0;   // in the first chapter: verses that end at it or later
    int endVerse = 0;     // in the last chapter: verses that start at it or earlier
    QString error;        // for the operator: "John 3 has 36 verses in KJV, not 40"; empty when the range is there

    bool ok() const { return error.isEmpty(); }
};
RangeBounds resolveRange(const VerseRange &range, const QString &translation, const BookSizes &sizes);

} // namespace visualis

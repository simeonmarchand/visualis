#pragma once

#include <QString>

namespace visualis {

// Text as global search compares it (#160): case-folded, accents and apostrophes dropped,
// punctuation and line breaks as single spaces. SQLite's LIKE folds only ASCII, so search
// matches in C++ against keys made by this.
QString searchKey(const QString &text);
// Whether every word of `queryKey` appears somewhere in `key`; both made by searchKey. False
// for an empty query.
bool hasEveryWord(const QString &key, const QString &queryKey);
// How well a title matches what the operator typed, as a fuzzy finder would (#183): 0 for no
// match, higher for a better one. Each word of the query matches by its letters in order
// ("amzgr" in "amazing grace"), or, from four letters, with one typo; words in any order.
// Letters together and at the start of words score more, and the whole query as typed more
// again. Both are searchKeys.
int fuzzyScore(QStringView key, QStringView queryKey);
// The score, on fuzzyScore's scale, of a song whose lyrics have the query as a phrase: below
// a title with the query's words, above one the letters are only scattered through.
int lyricScore(QStringView queryKey);

} // namespace visualis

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

} // namespace visualis

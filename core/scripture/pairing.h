#pragma once

#include "scripture/versesource.h"

#include <QList>
#include <QString>

// Pairing verses across translations, for readings that show more than one (Phase 4 spec,
// section 5, #209).
namespace visualis {

// The verses of `range` in `translation`, numbered as most translations number them, so they
// pair by number with another translation's. WEB has Romans 16:25-27, the closing doxology,
// at 14:24-26 (spike finding 5): there they come back as 16:25-27, and don't show in 14.
// A range past the end of a chapter in this translation (KJV ends Revelation 12 at 17, BSB
// at 18) returns the verses it has, and pairing shows the rest as gaps. The gaps fall at the
// end when the source stops the range (#340), and at the start for a range into the next chapter.
PassageResult pairableVerses(VerseSource &source, const QString &translation, const VerseRange &range);

// A translation's verses for a reference, one list per range of it.
struct RangedVerses {
    QString translation;
    QList<QList<Verse>> ranges;
};

// The translations' passages for `ranges`, each with one verse per row, in the same order:
// verses pair by chapter and number, a verse a translation leaves out is a gap (a missing
// verse with the row's number), and a row spans whatever any translation merges, with the
// verses of the others in it merged too.
QList<Passage> pairVerses(const QList<RangedVerses> &translations, const QList<VerseRange> &ranges);

} // namespace visualis

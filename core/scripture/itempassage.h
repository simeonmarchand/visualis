#pragma once

#include "scripture/passage.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <optional>

// What a scripture item keeps about its passage besides its reference (Phase 4 spec, section 6
// "Storage"): ServiceItem::passage, stored by servicejson, ServiceStore (service_item.passage)
// and the live journal. `body` stays the reference as written.
//
//   {"translations": ["KJV", "WEB"],
//    "layout": "single" | "side_by_side" | "alternating",
//    "pasted": {"NLT": {"text": "16 For God so loved the world…", "for": "John 3:16"}},
//    "breaks": {"JHN.3.17": "before", "JHN.3.18": "not_before"},
//    "referenceTemplate": "6f1c9a4e-…"}
//
// Every key is optional, and a reading at the defaults is {}. Keys Visualis doesn't know are
// kept through every edit.
//  - "translations": abbreviations, in the order the reading shows them. Empty: the church's
//    default translation, whatever it is when the reading shows. The single layout shows the
//    first; the others show two (#209).
//  - "layout": how more than one translation shows (#209). Missing or unknown: single.
//  - "pasted": text the operator pasted for a translation, by its abbreviation (#207), as
//    pasted; the parser reads it each time the reading expands. "for" is the reading's
//    reference when it was pasted: the text shows only while the reading names those verses,
//    since verse numbers alone can't tell John 3:16 from John 4:16 (#210).
//  - "breaks": slide breaks the operator moved in Reflow mode, by verseId (passage.h), as
//    SplitOptions::breaks has them. Verse ids are the same in every translation.
//  - "referenceTemplate": the template whose "reference" region draws the reference (#417).
//    If missing, the reading's own template draws the reference, as it draws the verses and attribution.
// This is the only code that reads or writes it.
namespace visualis {

enum class PassageLayout { Single, SideBySide, Alternating };

namespace itempassage {

QString layoutName(PassageLayout layout);   // "single", "side_by_side", "alternating"
std::optional<PassageLayout> layoutFromName(const QString &name);

// Once each (ignoring case), in order; what isn't a non-empty string is skipped.
QStringList translations(const QJsonObject &passage);
void setTranslations(QJsonObject &passage, const QStringList &abbrevs);
// The Reading tab's translation picker. In the single layout choosing a translation replaces
// the one chosen, and taking it out does nothing: one always shows. In the others choosing one
// adds it (beside the church's default, when the reading followed it) and taking one out
// removes it; taking out the last goes back to the church's default.
void chooseTranslation(QJsonObject &passage, const QString &abbrev, bool chosen, const QString &churchDefault);

PassageLayout layout(const QJsonObject &passage);
void setLayout(QJsonObject &passage, PassageLayout layout);

// Null if the item has none of its own. A value that isn't a uuid reads as none.
QUuid referenceTemplate(const QJsonObject &passage);
void setReferenceTemplate(QJsonObject &passage, const QUuid &templateId);

// Caps on what a reading stores, so one passage can't make the live journal too big to read
// after a crash (it refuses files over 4 MB): about 1 MB of pasted text at most, and far more
// breaks than kMaxScriptureVerses needs.
constexpr int kMaxPastedLength = 50'000;     // characters of one translation's pasted text
constexpr int kMaxPastedTranslations = 8;
constexpr int kMaxBreaks = 1'000;

// The translations with pasted text, sorted. Abbreviations are kept in capitals, so "nlt"
// and "NLT" are one.
QStringList pastedTranslations(const QJsonObject &passage);
QString pastedText(const QJsonObject &passage, const QString &abbrev);
// Whether the reading shows `abbrev` from its pasted text, even when that text is for other verses. If so, no other
// source is asked for that translation.
bool showsPasted(const QJsonObject &passage, const QString &abbrev);
// Text pasted while the reading's reference is `reference`. Empty text takes the
// translation's pasted text out. Over the caps, it changes nothing and says why. While the text
// it already keeps fits `reference`, as pastedFits checks, that text stays for the reference it
// was pasted for.
[[nodiscard]] QString setPastedText(QJsonObject &passage, const QString &abbrev, const QString &text,
                                    const QString &reference);
// The reading's reference when the translation's text was pasted; empty for none, or for text
// stored before #210 recorded it.
QString pastedFor(const QJsonObject &passage, const QString &abbrev);
// Whether the translation's pasted text is for the reading's verses: `reference` names the
// same verses as pastedFor (sameVerses). Text from before #210 is taken as fitting. Text
// that doesn't fit is kept, but never shown: paste it again for this reference. Text from
// before #210 is given its reference at the reading's next reference change.
bool pastedFits(const QJsonObject &passage, const QString &abbrev, const QString &reference);
// The reference the translation's pasted text is parsed against while the reading's reference is
// `reference`. It is the reference the text was pasted for, so the repeated verses of an
// overlapping reference still match after the reference merges (#331, #444). For text from
// before #210, it is `reference`. Empty when the text doesn't fit, as pastedFits checks, or when
// there is no text.
QString pastedAgainst(const QJsonObject &passage, const QString &abbrev, const QString &reference);

QHash<QString, SlideBreak> breaks(const QJsonObject &passage);
// No break: the splitter decides there again. False, changing nothing, for a new break past
// kMaxBreaks.
bool setBreak(QJsonObject &passage, const QString &verseId, std::optional<SlideBreak> slideBreak);
void clearBreaks(QJsonObject &passage);

// What a new reference did to a reading's passage.
struct ReferenceChange {
    QStringList pastedForOtherVerses;   // translations whose pasted text doesn't fit it, sorted
    bool breaksReset = false;
};
// The reading's reference went from `before` to `after`, typed by the operator or taken from
// Planning Center (#210). Text pasted before #210 without a recorded reference is recorded as
// pasted for `before`. With no `before`, it is recorded as "an earlier reference", which fits
// no verses. An unreadable `before` also fits no verses. This applies even when `after` names
// the same verses, so the repeats of an overlapping reference still match after the reference
// merges (#447). If sameVerses finds that `after` names other verses, the moved slide breaks
// name the old verses, so this clears them. Otherwise this never changes pasted text. pastedFits
// decides whether pasted text shows, from the reference it was pasted for. Translations and
// layout stay.
ReferenceChange referenceChanged(QJsonObject &passage, const QString &before, const QString &after);

// For a passage read from a file or the journal: drops what's over the caps, with a line for
// the operator per kind of thing dropped, and puts pasted keys in capitals. The library's own
// is loaded as stored, so a later build's larger caps survive this one.
QStringList trimToLimits(QJsonObject &passage);

} // namespace itempassage
} // namespace visualis

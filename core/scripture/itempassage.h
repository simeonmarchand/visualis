#pragma once

#include "scripture/passage.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

// What a scripture item keeps about its passage besides its reference (Phase 4 spec, section 6
// "Storage"): ServiceItem::passage, stored by servicejson, ServiceStore (service_item.passage)
// and the live journal. `body` stays the reference as written.
//
//   {"translations": ["KJV", "WEB"],
//    "layout": "single" | "side_by_side" | "alternating",
//    "pasted": {"NLT": {"text": "16 For God so loved the world…"}},
//    "breaks": {"JHN.3.17": "before", "JHN.3.18": "not_before"}}
//
// Every key is optional, and a reading at the defaults is {}. Keys Visualis doesn't know are
// kept through every edit.
//  - "translations": abbreviations, in the order the reading shows them. Empty: the church's
//    default translation, whatever it is when the reading shows. The single layout shows the
//    first; the others show two (#209).
//  - "layout": how more than one translation shows (#209). Missing or unknown: single.
//  - "pasted": text the operator pasted for a translation, by its abbreviation (#207), as
//    pasted; the parser reads it each time the reading expands. "staleFor", when there, is
//    the reference the text was pasted for before a re-import changed it (#210).
//  - "breaks": slide breaks the operator moved in Reflow mode, by verseId (passage.h), as
//    SplitOptions::breaks has them. Verse ids are the same in every translation.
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
// Empty text takes the translation's pasted text out. Over the caps it changes nothing and
// says why. Pasted text is for the reference as it is now, so it's no longer stale.
[[nodiscard]] QString setPastedText(QJsonObject &passage, const QString &abbrev, const QString &text);
// Planning Center changed the reading's reference from `reference` (#210): every pasted text
// is kept, marked as pasted for `reference`. Text already stale keeps the reference it was
// pasted for.
void markPastedStale(QJsonObject &passage, const QString &reference);
// The reference the translation's pasted text was pasted for, if it's stale; else empty.
QString pastedStaleFor(const QJsonObject &passage, const QString &abbrev);

QHash<QString, SlideBreak> breaks(const QJsonObject &passage);
// No break: the splitter decides there again. False, changing nothing, for a new break past
// kMaxBreaks.
bool setBreak(QJsonObject &passage, const QString &verseId, std::optional<SlideBreak> slideBreak);
void clearBreaks(QJsonObject &passage);

// For a passage read from a file or the journal: drops what's over the caps, with a line for
// the operator per kind of thing dropped, and puts pasted keys in capitals. The library's own
// is loaded as stored, so a later build's larger caps survive this one.
QStringList trimToLimits(QJsonObject &passage);

} // namespace itempassage
} // namespace visualis

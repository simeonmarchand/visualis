#pragma once

#include "scripture/itempassage.h"
#include "scripture/passage.h"
#include "service/service.h"
#include "song/song.h"
#include "template/template.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// Expansion (Phase 4 spec, section 5): a scripture item becomes a Song before liveItem runs,
// so the outputs, the journal and recovery handle it as they handle a song, with no network
// and no bibles.sqlite on recovery.
namespace visualis {

// How a template shows scripture, from its "scripture" key (Template::extra):
//   {"verseNumbers": true, "wordsOfJesusInRed": false, "wordsOfJesusColor": "#ff5a5a",
//    "translatorsItalics": true, "lordInSmallCaps": true, "psalmTitles": true,
//    "attribution": "every_slide" | "last_slide"}
// A key left out, or a value of the wrong type, keeps the default.
struct ScriptureOptions {
    bool verseNumbers = true;
    bool wordsOfJesusInRed = false;
    QString wordsOfJesusColor = QStringLiteral("#ff5a5a");
    bool translatorsItalics = true;   // KJV's words the translators added
    bool lordInSmallCaps = true;
    bool psalmTitles = true;
    bool attributionOnEverySlide = true;   // false: the last slide only
    // Not an option: the template has no attribution region, so liveItem ends the passage
    // with it, and the splitter leaves room for it.
    bool attributionInPassage = false;
    // Not options either: the template has "main_2" and "attribution_2", side by side's second
    // column (#209). Without main_2, side by side alternates; without attribution_2, the second
    // translation's attribution ends its column.
    bool secondColumn = false;
    bool secondAttribution = false;

    bool operator==(const ScriptureOptions &) const = default;
};
ScriptureOptions scriptureOptions(const Template &tmpl);

// The most verses a reading shows (Psalm 119, the longest chapter, has 176), so a reference
// like "Psalm 1-150" can't tie up the GUI thread splitting thousands of verses.
constexpr int kMaxScriptureVerses = 400;

// A verse's markup (<wj> <i> <sc> <br>, the rest escaped) as Qt StyledText. StyledText has no
// small caps, so LORD is drawn in capitals with all but the first letter at 80% size. A poetry
// break is a space, as the splitter measured it.
QString styledVerseMarkup(const QString &markup, const ScriptureOptions &options);

// The reference a reading shows: its body as written, else its title.
QString readingReference(const ServiceItem &item);

struct ReadReference;

// Points a reading at `read`, which must be ok(): the body becomes the reference as written, a
// title that named the old verses, such as "Jn 3:16" on a "John 3:16" passage, changes with it, and
// itempassage::referenceChanged updates the passage.
void setReadingReference(ServiceItem &item, const ReadReference &read);

// A new reading of `read`, which must be ok(), in `translation`. When `translation` is empty or `churchDefault`, the
// reading stores no translation, so it uses the church's default even after that changes (#637).
ServiceItem newReading(const ReadReference &read, const QString &translation, const QString &churchDefault);

// A translation to look the passage up in, and what its slides credit.
struct ScriptureTranslation {
    QString abbrev;        // "KJV"
    QString attribution;   // attribution_short, or the full notice where one is required
};

// The translations a reading shows, in order, each followed by the one to try in its place
// (#206, #209): the ones its passage picks (the single layout shows the first), else the
// church's default; each then the fallback, unless it's that one.
QList<QStringList> readingTranslations(const QJsonObject &passage, const QString &churchDefault,
                                       const QString &fallback);

// A verse as Reflow mode lists it, to move the slide breaks between verses (#206). A verse cut
// across slides is listed on each slide it's on, its later parts marked `continued`, so every
// slide has a first row.
struct ReadingVerse {
    QString id;               // verseId: where a moved break is kept
    QString number;           // "16", "1–2"; empty for a psalm title
    QString text;             // plain: the verse, or this slide's part of it
    int slide = 0;            // the song group it's on (in alternating, its first translation's)
    bool startsSlide = false; // the first on that slide
    bool continued = false;   // a later part of a cut verse: no break can be moved before it
    VerseRange range;         // the verse or the merged verses it is; verse 0 for a psalm title

    bool operator==(const ReadingVerse &) const = default;
};

struct ScriptureExpansion {
    std::optional<Song> song;   // none when the passage can't be shown
    QStringList warnings;       // for the operator: a reference that can't be read, a fallback
    QStringList leftOut;        // those of `warnings` that say some of the passage's verses don't show
    // For each translation the reading picks, in order, the one showing for it (itself or its
    // fallback); empty for one that doesn't show. Empty with no song.
    QStringList translations;
    QList<ReadingVerse> verses; // the first translation's, in reading order, slide by slide
    QString attribution;        // the first translation's, as plain text; the song's regionText has it escaped
    bool fromApiBible = false;  // `verses` are text fetched from API.Bible, which limits how much is printed (#208)
};

// The Song a scripture item shows: its reference (`body`, else its title) looked up in the
// first of `translations` that has it, with a warning when that isn't the first, split into
// slides with `measure` at `mainStyle`'s sizes and the breaks the operator moved (the
// item's passage, itempassage.h). Each slide is a group labelled with its verse
// range, with the passage as plain text in its slide and as StyledText in regionText "main",
// and its "reference" and "attribution". Its template is the built-in scripture one; the
// item's own choice wins in liveItem. Group ids come from the item and each slide's first
// verse, so they're the same each time the service loads. A passage over kMaxScriptureVerses
// shows its start, with a warning.
ScriptureExpansion expandScripture(const ServiceItem &item, VerseSource &source,
                                   const QList<ScriptureTranslation> &translations, const ScriptureOptions &options,
                                   const RegionStyle &mainStyle, const TextMeasure &measure);

// How each layout (itempassage.h) shows more than one translation (spec section 5, #209):
//  - Single: one translation.
//  - SideBySide: two columns, "main" and "main_2", with "attribution" and "attribution_2".
//    Verses pair by number, and a verse one translation leaves out is a gap (its number alone).
//    A slide holds what the longer of each pair of verses fits. Translations past the first two
//    that can be shown aren't, with a warning.
//  - Alternating: each slide's verses in the first translation, then the same verses in each
//    other translation, split on their own.
// The same for one or more translations shown in `layout`. Each entry of `shown` is a
// translation to show followed by the ones to try in its place (its fallback); one already
// shown isn't tried again. With more than one translation, verses pair in the numbering most
// translations use: where WEB has Romans 16:25-27 at 14:24-26, those verses show as 16:25-27.
// Group ids come from each slide's first verse, as for one translation, and in Alternating
// from its translation too. Side by side's template is the built-in side-by-side one. When
// only one translation can be shown, it shows as Single. Alternating shares
// kMaxScriptureVerses among its translations.
ScriptureExpansion expandScripture(const ServiceItem &item, VerseSource &source,
                                   const QList<QList<ScriptureTranslation>> &shown, PassageLayout layout,
                                   const ScriptureOptions &options, const RegionStyle &mainStyle,
                                   const TextMeasure &measure);

} // namespace visualis

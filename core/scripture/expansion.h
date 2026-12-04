#pragma once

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

// A translation to look the passage up in, and what its slides credit.
struct ScriptureTranslation {
    QString abbrev;        // "KJV"
    QString attribution;   // attribution_short, or the full notice where one is required
};

// The translations a reading tries, in order (#206): the first its passage picks (the single
// layout shows one), else the church's default; then the fallback, unless it's that one.
QStringList readingTranslations(const QJsonObject &passage, const QString &churchDefault, const QString &fallback);

// A verse as Reflow mode lists it, to move the slide breaks between verses (#206). A verse cut
// across slides is listed on each slide it's on, its later parts marked `continued`, so every
// slide has a first row.
struct ReadingVerse {
    QString id;               // verseId: where a moved break is kept
    QString number;           // "16", "1–2"; empty for a psalm title
    QString text;             // plain: the verse, or this slide's part of it
    int slide = 0;            // the slide it's on
    bool startsSlide = false; // the first on that slide
    bool continued = false;   // a later part of a cut verse: no break can be moved before it

    bool operator==(const ReadingVerse &) const = default;
};

struct ScriptureExpansion {
    std::optional<Song> song;   // none when the passage can't be shown
    QStringList warnings;       // for the operator: a reference that can't be read, a fallback
    QString translation;        // the one it shows; empty with no song
    QList<ReadingVerse> verses; // in reading order, slide by slide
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

} // namespace visualis

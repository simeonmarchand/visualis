#pragma once

#include "song.h"

#include <QByteArray>
#include <QJsonObject>
#include <QHash>
#include <QString>
#include <QStringList>

namespace visualis {

// How big a song may be, so one huge file (an import, a crash journal) can't make the GUI
// thread save tens of thousands of rows or expand millions of slides (#83). A false refusal
// on a Sunday is worse than a slow import, so each is at least 18x the largest in the
// church's ProPresenter library (151 songs, measured 2026-11: 24 groups, 15 slides in a
// group, 41 slides, 2 arrangements, 36 steps, 555 characters in a slide, 71 played).
namespace songlimits {
constexpr int kGroups = 500;
constexpr int kSlidesPerGroup = 500;
constexpr int kSlides = 10'000;           // in all groups together
constexpr int kArrangements = 100;
constexpr int kSteps = 1'000;             // per arrangement, or a played sequence
constexpr int kCharactersPerSlide = 10'000;   // also per region text (Group::regionText)
constexpr int kImagePath = 4096;          // a slide image's path (Group::slideImages): Linux's PATH_MAX, above macOS's 1024
constexpr int kRegionTexts = 32;          // per group: as many regions as a template may have
constexpr int kPlayedSlides = 10'000;     // one arrangement expanded (songSlides)
// Slide overrides as compact JSON (#95). One with every property set is under 1 KB.
constexpr int kSlideOverrideBytes = 16 * 1024;
constexpr int kOverrideBytes = 1024 * 1024;   // all of a song's together
} // namespace songlimits

// Why the song is over a limit, for the operator ("too many groups: 40,000; the limit is
// 500"), or empty when it's within all of them. Cheap: it never expands the song.
QString songLimitError(const Song &song);

// Slide overrides are bounded on write: SongStore refuses a song for this. What a library
// already holds (stored before the limits) is kept as stored and may be written back
// unchanged: each override in `stored.oversized` as many times as it's stored, and a total up
// to `stored.total`. Rendering and the editor leave an oversized one out
// (slideOverrideAsShown), and imports drop it (dropOversizedOverrides). Empty when within them.
struct StoredOverrides {
    QHash<QByteArray, int> oversized;   // compact JSON -> how many slides store it
    qint64 total = 0;
};
QString overrideLimitError(const Song &song, const StoredOverrides &stored = {});
bool slideOverrideTooLarge(const QJsonObject &override);
// The override as a slide shows with it: empty when it's over kSlideOverrideBytes.
QJsonObject slideOverrideAsShown(const QJsonObject &override);
// One warning, for the operator, per slide override left out as shown.
QStringList oversizedSlideOverrideWarnings(const Song &song);
// For a song coming in (an import): empties each override left out as shown, and all of them
// if the song's are still over kOverrideBytes; the warnings above, and one for the total.
QStringList dropOversizedOverrides(Song &song);

// The same wording for any one limit.
QString limitError(const QString &what, qint64 count, int limit);

} // namespace visualis

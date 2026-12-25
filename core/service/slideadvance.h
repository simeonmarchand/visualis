#pragma once

#include <QString>

#include <optional>

namespace visualis {

// A service item's slide timer (GLOSSARY.md "Slide timer", #377). The item moves through its slides by
// itself. overrides::slideAdvance reads the timer from the item, and SlideTimer (app/live/slidetimer.h)
// runs it.
struct SlideAdvance {
    enum class Then { Stay, StartOver, NextItem };   // after the last slide
    int seconds = 0;   // how long each slide stays, from 1 to kMaxAdvanceSeconds
    Then then = Then::Stay;
    bool operator==(const SlideAdvance &) const = default;
};

inline constexpr int kMaxAdvanceSeconds = 60 * 60;
// Returns nothing if a slide timer can't have that number of seconds.
std::optional<int> validAdvanceSeconds(int seconds);

// "stay", "startOver" or "nextItem".
QString advanceThenName(SlideAdvance::Then then);
std::optional<SlideAdvance::Then> advanceThenFromName(const QString &name);

// The setting as the operator reads it, for example "Each slide stays for 10 seconds, then it starts over".
// `someHaveOwnTime` says whether some of the item's slides have their own time (#602).
QString advanceText(const SlideAdvance &advance, bool someHaveOwnTime = false);

} // namespace visualis

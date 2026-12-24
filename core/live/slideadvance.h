#pragma once

#include <QString>

#include <optional>

namespace visualis {

// A service item's slide timer (GLOSSARY.md "Slide timer", #377). The item moves through its slides by
// itself. overrides::slideAdvance reads it from the item, and SlideTimer (app/live/slidetimer.h) runs it.
struct SlideAdvance {
    enum class Then { Stay, StartOver, NextItem };   // after the last slide
    int seconds = 0;   // how long each slide stays, from 1 to kMaxAdvanceSeconds
    Then then = Then::Stay;
    bool operator==(const SlideAdvance &) const = default;
};

inline constexpr int kMaxAdvanceSeconds = 60 * 60;
// Returns nothing for a number of seconds a slide timer can't have.
std::optional<int> validAdvanceSeconds(int seconds);

// "stay", "startOver" or "nextItem".
QString advanceThenName(SlideAdvance::Then then);
std::optional<SlideAdvance::Then> advanceThenFromName(const QString &name);

// The setting as the operator reads it, for example "Each slide stays for 10 seconds, then it starts over".
QString advanceText(const SlideAdvance &advance);

// What a slide timer does when the slide's time is over. Stay means it does nothing.
enum class SlideStep { Stay, NextSlide, StartOver, NextItem };
// The step from slide `index` of `count`, where -1 means no slide is showing. `anotherItem` is whether
// Next has an item to go to after the last slide. One slide never starts over, because taking the same
// slide live again would repeat its transition.
SlideStep slideStepAfter(const SlideAdvance &advance, int index, int count, bool anotherItem);

} // namespace visualis

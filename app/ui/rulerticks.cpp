#include "rulerticks.h"

#include <algorithm>
#include <cmath>

namespace {

// The widest label, "-1000", is about 40 px wide and starts just after its tick.
constexpr double kMinLabelGapPx = 60;

} // namespace

RulerTicks RulerScale::ticks(double scale, double from, double to)
{
    if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(from) || !std::isfinite(to) || from > to)
        return {};

    // The labels are 1, 2 or 5 times a power of ten apart, and at least 10 so that every tick is on a
    // whole reference pixel.
    const double minGap = std::max(10.0, kMinLabelGapPx / scale);
    const double decade = std::pow(10, std::floor(std::log10(minGap)));
    RulerTicks ticks;
    if (minGap <= decade) {
        ticks.perLabel = 10;
        ticks.step = decade / 10;
    } else if (minGap <= 2 * decade) {
        ticks.perLabel = 4;
        ticks.step = decade / 2;
    } else if (minGap <= 5 * decade) {
        ticks.perLabel = 5;
        ticks.step = decade;
    } else {
        ticks.perLabel = 10;
        ticks.step = decade;
    }
    ticks.first = int(std::ceil(from / ticks.step));
    ticks.count = int(std::floor(to / ticks.step)) - ticks.first + 1;
    return ticks;
}

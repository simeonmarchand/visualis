#include "rulerticks.h"

#include <cmath>

namespace {

// The widest label, "-1000", is about 40 px wide and starts just after its tick.
constexpr double kMinLabelGapPx = 60;

struct LabelGap
{
    int multiple;   // of a power of ten
    int perLabel;
};
constexpr LabelGap kLabelGaps[] = {{1, 10}, {2, 4}, {5, 5}};

} // namespace

RulerTicks RulerScale::ticks(double scale, double from, double to)
{
    // The search below ends only if the scale is above 0.
    if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(from) || !std::isfinite(to) || from > to)
        return {};

    // The search starts at 10, so every tick is on a whole reference pixel.
    for (double decade = 10;; decade *= 10) {
        for (const LabelGap &gap : kLabelGaps) {
            if (gap.multiple * decade * scale < kMinLabelGapPx)
                continue;
            const double step = gap.multiple * decade / gap.perLabel;
            const int first = int(std::ceil(from / step));
            return {step, gap.perLabel, first, int(std::floor(to / step)) - first + 1};
        }
    }
}

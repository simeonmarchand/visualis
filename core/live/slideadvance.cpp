#include "live/slideadvance.h"

#include <QStringList>

#include <array>
#include <utility>

namespace visualis {

namespace {
const std::array<std::pair<SlideAdvance::Then, QString>, 3> kThenNames{{
    {SlideAdvance::Then::Stay, QStringLiteral("stay")},
    {SlideAdvance::Then::StartOver, QStringLiteral("startOver")},
    {SlideAdvance::Then::NextItem, QStringLiteral("nextItem")},
}};
} // namespace

std::optional<int> validAdvanceSeconds(int seconds)
{
    return seconds >= 1 && seconds <= kMaxAdvanceSeconds ? std::optional(seconds) : std::nullopt;
}

QString advanceThenName(SlideAdvance::Then then)
{
    for (const auto &[t, name] : kThenNames) {
        if (t == then)
            return name;
    }
    return {};
}

std::optional<SlideAdvance::Then> advanceThenFromName(const QString &name)
{
    for (const auto &[t, n] : kThenNames) {
        if (n == name)
            return t;
    }
    return std::nullopt;
}

QString advanceText(const SlideAdvance &advance)
{
    const auto counted = [](int n, const QString &unit) {
        return QStringLiteral("%1 %2%3").arg(n).arg(unit, n == 1 ? QString() : QStringLiteral("s"));
    };
    QStringList time;
    if (const int minutes = advance.seconds / 60; minutes > 0)
        time << counted(minutes, QStringLiteral("minute"));
    if (const int seconds = advance.seconds % 60; seconds > 0)
        time << counted(seconds, QStringLiteral("second"));
    const QString after = advance.then == SlideAdvance::Then::StartOver ? QStringLiteral(", then it starts over")
                        : advance.then == SlideAdvance::Then::NextItem  ? QStringLiteral(", then the next item starts")
                                                                        : QStringLiteral(", and the last one stays up");
    return QStringLiteral("Each slide stays for %1%2").arg(time.join(QLatin1Char(' ')), after);
}

SlideStep slideStepAfter(const SlideAdvance &advance, int index, int count, bool anotherItem)
{
    if (index < 0 || index >= count)
        return SlideStep::Stay;
    if (index + 1 < count)
        return SlideStep::NextSlide;
    if (advance.then == SlideAdvance::Then::StartOver && count > 1)
        return SlideStep::StartOver;
    if (advance.then == SlideAdvance::Then::NextItem && anotherItem)
        return SlideStep::NextItem;
    return SlideStep::Stay;
}

} // namespace visualis

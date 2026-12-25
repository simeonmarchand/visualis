#include "service/slideadvance.h"

#include "media/mediaasset.h"

#include <utility>

namespace visualis {

namespace {
constexpr std::pair<SlideAdvance::Then, const char *> kThenNames[] = {
    {SlideAdvance::Then::Stay, "stay"},
    {SlideAdvance::Then::StartOver, "startOver"},
    {SlideAdvance::Then::NextItem, "nextItem"},
};
} // namespace

std::optional<int> validAdvanceSeconds(int seconds)
{
    return seconds >= 1 && seconds <= kMaxAdvanceSeconds ? std::optional(seconds) : std::nullopt;
}

QString advanceThenName(SlideAdvance::Then then)
{
    for (const auto &[t, name] : kThenNames) {
        if (t == then)
            return QString::fromLatin1(name);
    }
    return {};
}

std::optional<SlideAdvance::Then> advanceThenFromName(const QString &name)
{
    for (const auto &[t, n] : kThenNames) {
        if (name == QLatin1String(n))
            return t;
    }
    return std::nullopt;
}

QString advanceText(const SlideAdvance &advance, bool someHaveOwnTime)
{
    const QString after = advance.then == SlideAdvance::Then::StartOver ? QStringLiteral(", then it starts over")
                        : advance.then == SlideAdvance::Then::NextItem  ? QStringLiteral(", then the next item starts")
                                                                        : QStringLiteral(", and the last one stays up");
    const QString stay = someHaveOwnTime ? QStringLiteral("Slides stay for %1, some have their own time%2")
                                         : QStringLiteral("Each slide stays for %1%2");
    return stay.arg(lengthInWords(advance.seconds), after);
}

} // namespace visualis

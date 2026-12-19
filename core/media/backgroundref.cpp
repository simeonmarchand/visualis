#include "media/backgroundref.h"

#include "library/hexcolor.h"

namespace visualis {

QString BackgroundRef::toString() const
{
    return isColor() ? color : asset.isNull() ? QString() : asset.toString(QUuid::WithoutBraces);
}

BackgroundRef colorBackground(const QString &color)
{
    BackgroundRef ref;
    if (const std::optional<QString> stored = storedColor(color))
        ref.color = *stored;
    return ref;
}

BackgroundRef backgroundFromString(const QString &s)
{
    if (s.startsWith(QLatin1Char('#')))
        return colorBackground(s);
    return QUuid::fromString(s);
}

} // namespace visualis

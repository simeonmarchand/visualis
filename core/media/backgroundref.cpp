#include "media/backgroundref.h"

#include "library/hexcolor.h"

namespace visualis {

BackgroundRef BackgroundRef::media(const QUuid &asset)
{
    BackgroundRef ref;
    ref.m_asset = asset;
    return ref;
}

BackgroundRef BackgroundRef::solid(const QString &color)
{
    BackgroundRef ref;
    if (const std::optional<QString> stored = storedColor(color))
        ref.m_color = *stored;
    return ref;
}

QString BackgroundRef::toString() const
{
    return isColor() ? m_color : m_asset.isNull() ? QString() : m_asset.toString(QUuid::WithoutBraces);
}

BackgroundRef backgroundFromString(const QString &s)
{
    if (s.startsWith(QLatin1Char('#')))
        return BackgroundRef::solid(s);
    return BackgroundRef::media(QUuid::fromString(s));
}

} // namespace visualis

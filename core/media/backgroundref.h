#pragma once

#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

// A background that a song, group, service, service item or slide names (plan 5.2 Layers). It is a
// media asset or a solid color (#399), never both. It is stored as one string, the asset id without
// braces or "#RRGGBB", in the same columns and JSON keys that held only asset ids before.
class BackgroundRef
{
public:
    BackgroundRef() = default;   // none
    // None when `asset` is null.
    static BackgroundRef media(const QUuid &asset);
    // None when `color` isn't "#rrggbb" in upper or lower case.
    static BackgroundRef solid(const QString &color);

    // The media asset, or null for none or a color.
    QUuid mediaAsset() const { return m_asset; }
    // "#RRGGBB" for a color, else empty.
    QString color() const { return m_color; }
    bool isNull() const { return m_asset.isNull() && m_color.isEmpty(); }
    bool isColor() const { return !m_color.isEmpty(); }
    // The stored form, empty for none.
    QString toString() const;

    bool operator==(const BackgroundRef &) const = default;

private:
    QUuid m_asset;
    QString m_color;
};

// Reads the stored form. Anything that isn't an asset id or "#rrggbb" in upper or lower case is
// none.
BackgroundRef backgroundFromString(const QString &s);
// Reads a setter's input. "" is none, and anything else that isn't a background is nullopt, so a
// setter can refuse it instead of clearing the saved background.
std::optional<BackgroundRef> parseBackground(const QString &s);

} // namespace visualis

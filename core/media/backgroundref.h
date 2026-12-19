#pragma once

#include <QString>
#include <QUuid>

namespace visualis {

// A background that a song, group, service, service item or slide names (plan 5.2 Layers): a
// media asset, or a solid colour (#399). Stored as one string, the asset id without braces or
// "#RRGGBB", in the same columns and JSON keys that held only asset ids before.
struct BackgroundRef {
    QUuid asset;
    QString color;   // "#RRGGBB" when it's a colour; then `asset` is null

    BackgroundRef() = default;
    // Implicit, so an asset id goes wherever a background does.
    BackgroundRef(const QUuid &asset) : asset(asset) {}

    bool isNull() const { return asset.isNull() && color.isEmpty(); }
    bool isColor() const { return !color.isEmpty(); }
    // The stored form, empty for none.
    QString toString() const;

    bool operator==(const BackgroundRef &) const = default;
};

// Reads the stored form. Anything that isn't an asset id or "#rrggbb" (either case) is none.
BackgroundRef backgroundFromString(const QString &s);
// A colour background; none when `color` isn't "#rrggbb".
BackgroundRef colorBackground(const QString &color);

} // namespace visualis

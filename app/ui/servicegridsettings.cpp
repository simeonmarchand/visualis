#include "ui/servicegridsettings.h"

namespace {
constexpr auto kViewKey = "show/service-view";
constexpr auto kTileWidthKey = "show/service-tile-width";
} // namespace

ServiceGridSettings::ServiceGridSettings(QObject *parent)
    : QObject(parent)
    , m_view(kViewKey, Grid)
    , m_tileWidth(kTileWidthKey, kMinTileWidth, kMaxTileWidth, kDefaultTileWidth)
{
}

void ServiceGridSettings::setView(View view)
{
    if (m_view.set(view))
        emit viewChanged();
}

void ServiceGridSettings::setTileWidth(int width)
{
    if (m_tileWidth.set(width))
        emit tileWidthChanged();
}

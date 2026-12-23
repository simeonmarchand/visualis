#include "ui/servicegridsettings.h"

namespace {
constexpr auto kViewKey = "show/service-view";
constexpr auto kTileWidthKey = "show/service-tile-width";
} // namespace

ServiceGridSettings::ServiceGridSettings(QObject *parent)
    : QObject(parent)
    , m_view(savedEnum(kViewKey, Grid))
    , m_tileWidth(kTileWidthKey, kMinTileWidth, kMaxTileWidth, kDefaultTileWidth)
{
}

void ServiceGridSettings::setView(View view)
{
    if (view == m_view || !saveEnum(kViewKey, view))
        return;
    m_view = view;
    emit viewChanged();
}

void ServiceGridSettings::setTileWidth(int width)
{
    if (m_tileWidth.set(width))
        emit tileWidthChanged();
}

#include "ui/mediapanesettings.h"

namespace {
constexpr auto kViewKey = "media/view";
constexpr auto kTileWidthKey = "media/tile-width";
} // namespace

MediaPaneSettings::MediaPaneSettings(QObject *parent)
    : QObject(parent)
    , m_view(kViewKey, Grid)
    , m_tileWidth(kTileWidthKey, kMinTileWidth, kMaxTileWidth, kDefaultTileWidth)
{
}

void MediaPaneSettings::setView(View view)
{
    if (m_view.set(view))
        emit viewChanged();
}

void MediaPaneSettings::setTileWidth(int width)
{
    if (m_tileWidth.set(width))
        emit tileWidthChanged();
}

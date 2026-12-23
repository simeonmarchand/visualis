#include "ui/mediapanesettings.h"

#include <algorithm>

namespace {
constexpr auto kViewKey = "media/view";
constexpr auto kTileWidthKey = "media/tile-width";
} // namespace

MediaPaneSettings::MediaPaneSettings(QObject *parent)
    : QObject(parent)
    , m_view(savedEnum(kViewKey, Grid))
    , m_tileWidth(kTileWidthKey, kMinTileWidth, kMaxTileWidth, kDefaultTileWidth)
{
}

void MediaPaneSettings::setView(View view)
{
    if (view == m_view || !saveEnum(kViewKey, view))
        return;
    m_view = view;
    emit viewChanged();
}

void MediaPaneSettings::setTileWidth(int width)
{
    if (m_tileWidth.set(width))
        emit tileWidthChanged();
}

int MediaPaneSettings::columnsFor(int width, int tileWidth)
{
    return std::max(1, width / std::max(1, tileWidth));
}

qreal MediaPaneSettings::scrollToKeep(qreal rowTop, qreal rowHeight, qreal offset, qreal viewHeight,
                                      qreal contentHeight)
{
    const qreal shownOffset = std::clamp(offset, 0.0, std::max(0.0, viewHeight - rowHeight));
    return std::clamp(rowTop - shownOffset, 0.0, std::max(0.0, contentHeight - viewHeight));
}

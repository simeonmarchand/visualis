#pragma once

#include "ui/viewsetting.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

// The media pane's view (#575), which is a grid of thumbnails or a list, and the grid's
// minimum tile width. All Media and every playlist share both. The app's settings store them, so the
// next run opens with the same view and width.
class MediaPaneSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(View view READ view WRITE setView NOTIFY viewChanged)
    // The grid's minimum tile width in px. The columns share any width left over.
    Q_PROPERTY(int tileWidth READ tileWidth WRITE setTileWidth NOTIFY tileWidthChanged)
    Q_PROPERTY(int minTileWidth READ minTileWidth CONSTANT)
    Q_PROPERTY(int maxTileWidth READ maxTileWidth CONSTANT)

public:
    enum View { Grid, List };
    Q_ENUM(View)

    static constexpr int kMinTileWidth = 80;        // three columns at the pane's usual width
    static constexpr int kMaxTileWidth = 200;       // one column in a pane up to 399 px wide
    static constexpr int kDefaultTileWidth = 100;   // two columns, down to the pane's narrowest width

    explicit MediaPaneSettings(QObject *parent = nullptr);

    View view() const { return m_view.value(); }
    // Ignores a number that isn't a View.
    void setView(View view);
    int tileWidth() const { return m_tileWidth.value(); }
    // Clamps `width` to [minTileWidth, maxTileWidth].
    void setTileWidth(int width);
    static int minTileWidth() { return kMinTileWidth; }
    static int maxTileWidth() { return kMaxTileWidth; }

signals:
    void viewChanged();
    void tileWidthChanged();

private:
    ViewSetting<View> m_view;
    TileWidthSetting m_tileWidth;
};

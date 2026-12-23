#pragma once

#include "ui/viewsetting.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

// How the media pane shows its files (#575): as a grid of thumbnails or as a list, and the grid's
// minimum tile width. All Media and every playlist share both. The app's settings store them, so the
// next run opens the same way. It also works out where the pane's tiles go.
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
    static constexpr int kMaxTileWidth = 200;       // one column at the pane's usual width
    static constexpr int kDefaultTileWidth = 100;   // two columns, down to the pane's narrowest width

    explicit MediaPaneSettings(QObject *parent = nullptr);

    View view() const { return m_view; }
    // Ignores a number that isn't a View.
    void setView(View view);
    int tileWidth() const { return m_tileWidth.value(); }
    // Clamps `width` to [minTileWidth, maxTileWidth].
    void setTileWidth(int width);
    static int minTileWidth() { return kMinTileWidth; }
    static int maxTileWidth() { return kMaxTileWidth; }

    // How many columns of at least `tileWidth` fit in a grid `width` wide. At least 1.
    Q_INVOKABLE static int columnsFor(int width, int tileWidth);
    // Where to scroll so that a row, now at `rowTop` in the content, is `offset` below the top of the
    // view, where it was before the tiles moved. The whole row is in view if it fits.
    Q_INVOKABLE static qreal scrollToKeep(qreal rowTop, qreal rowHeight, qreal offset, qreal viewHeight,
                                          qreal contentHeight);

signals:
    void viewChanged();
    void tileWidthChanged();

private:
    View m_view;
    TileWidthSetting m_tileWidth;
};

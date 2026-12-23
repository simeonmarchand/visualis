#pragma once

#include "ui/viewsetting.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

// How Show mode shows the open service (#410). It shows a grid of tiles, a list of thumbnails with
// their text, or the text alone. It also holds the grid's minimum tile width. The app's settings
// store both, like other UI choices, so the next run opens the same way.
class ServiceGridSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(View view READ view WRITE setView NOTIFY viewChanged)
    // The grid's minimum tile width in px. The columns share any width left over.
    Q_PROPERTY(int tileWidth READ tileWidth WRITE setTileWidth NOTIFY tileWidthChanged)
    Q_PROPERTY(int minTileWidth READ minTileWidth CONSTANT)
    Q_PROPERTY(int maxTileWidth READ maxTileWidth CONSTANT)
    Q_PROPERTY(int defaultTileWidth READ defaultTileWidth CONSTANT)

public:
    enum View { Grid, List, Text };
    Q_ENUM(View)

    static constexpr int kMinTileWidth = 160;
    static constexpr int kMaxTileWidth = 340;
    static constexpr int kDefaultTileWidth = 220;

    explicit ServiceGridSettings(QObject *parent = nullptr);

    View view() const { return m_view.value(); }
    // Ignores a number that isn't a View.
    void setView(View view);
    int tileWidth() const { return m_tileWidth.value(); }
    // Clamps `width` to [minTileWidth, maxTileWidth].
    void setTileWidth(int width);
    static int minTileWidth() { return kMinTileWidth; }
    static int maxTileWidth() { return kMaxTileWidth; }
    static int defaultTileWidth() { return kDefaultTileWidth; }

signals:
    void viewChanged();
    void tileWidthChanged();

private:
    ViewSetting<View> m_view;
    TileWidthSetting m_tileWidth;
};

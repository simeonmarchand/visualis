#pragma once

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

// How Show mode shows the open service (#410): as a grid of tiles, a list of thumbnails with
// their text, or the text alone, and how wide the grid's tiles are at least. Kept in the
// app's settings, like other UI choices, so the next run opens the same way.
class ServiceGridSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(View view READ view WRITE setView NOTIFY viewChanged)
    // The grid's least tile width in px; its columns share any width left over.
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
    // Saves a width still waiting to be saved.
    ~ServiceGridSettings() override;

    View view() const { return m_view; }
    // Ignores a number that isn't a View.
    void setView(View view);
    int tileWidth() const { return m_tileWidth; }
    // Holds `width` to [minTileWidth, maxTileWidth]. A slider drag sets it many times a second,
    // so it's saved once it has stayed put for a moment.
    void setTileWidth(int width);
    static int minTileWidth() { return kMinTileWidth; }
    static int maxTileWidth() { return kMaxTileWidth; }
    static int defaultTileWidth() { return kDefaultTileWidth; }

signals:
    void viewChanged();
    void tileWidthChanged();

private:
    void saveTileWidth();

    QTimer m_saveTileWidth;
    View m_view = Grid;
    int m_tileWidth = kDefaultTileWidth;
};

#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <functional>

// The mask of each output (#436). It keeps the picture's edges black, for a screen that isn't a full
// rectangle. OutputMask.qml draws it, and the operator sets it on the Displays tab of Settings.
//
// A mask belongs to the room and its screen, so it is saved on this Mac. It isn't live state: a
// slide, Clear All and Black leave it alone. The livestream has none, because black would hide
// its key color.
class OutputMasks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Each output that can have a mask, by role: {shape, left, right, top, bottom, corner}. The sides are
    // how much is cut off, in percent of the output's width or height. `corner` is the radius of a rounded
    // rectangle, in percent of the visible part's shorter side.
    Q_PROPERTY(QVariantMap masks READ masks NOTIFY changed)
    // The outputs whose mask isn't Off.
    Q_PROPERTY(QStringList maskedRoles READ maskedRoles NOTIFY changed)
    // The limits of the sizes, in percent. Two opposite sides at the most still leave a tenth visible.
    Q_PROPERTY(double largestSide MEMBER kLargestSide CONSTANT)
    Q_PROPERTY(double smallestCorner MEMBER kSmallestCorner CONSTANT)
    Q_PROPERTY(double largestCorner MEMBER kLargestCorner CONSTANT)

public:
    // Saved by name, so renumbering doesn't change a saved mask.
    enum Shape { Off, Rectangle, RoundedRectangle, Ellipse };
    Q_ENUM(Shape)
    enum Side { Left, Right, Top, Bottom };
    Q_ENUM(Side)

    explicit OutputMasks(QObject *parent = nullptr);
    ~OutputMasks() override;

    QVariantMap masks() const;
    QStringList maskedRoles() const;

    // Each change shows at once. It's saved when the operator stops changing the mask for a moment, or
    // when this object is destroyed. Sizes are clamped to their limits and rounded to half a percent.
    // Off keeps the sizes for the next time.
    Q_INVOKABLE void setShape(const QString &role, OutputMasks::Shape shape);
    Q_INVOKABLE void setSide(const QString &role, OutputMasks::Side side, double percent);
    Q_INVOKABLE void setCorner(const QString &role, double percent);
    // Cuts nothing off the sides, and puts the corner size back to the usual one. Keeps the shape.
    Q_INVOKABLE void resetSizes(const QString &role);

signals:
    void changed();

private:
    static constexpr double kLargestSide = 45;
    static constexpr double kSmallestCorner = 1;
    static constexpr double kLargestCorner = 50;
    static constexpr double kUsualCorner = 10;

    struct Mask
    {
        Shape shape = Off;
        std::array<double, 4> sides{};   // by Side
        double corner = kUsualCorner;
        bool operator==(const Mask &) const = default;
    };

    static Mask savedMask(const QString &role);
    // Refuses and logs an output that can't have a mask.
    void change(const QString &role, const std::function<void(Mask &)> &edit);
    void save();

    QHash<QString, Mask> m_masks;
    QSet<QString> m_unsaved;
    QTimer m_saveSoon;
};

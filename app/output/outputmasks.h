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
// A mask belongs to the room and its screen, so it is saved on this Mac. It isn't live state, so a
// slide, Clear All and Black don't change it. The livestream has no mask, because black would hide
// its key color.
class OutputMasks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The outputs that can have a mask.
    Q_PROPERTY(QStringList roles READ roles CONSTANT)
    // The mask of each output in `roles`: {shape, left, right, top, bottom, corner}. Each side is how much
    // is cut off, in percent of the output's width or height. `corner` is the radius of a rounded rectangle,
    // in percent of the visible part's shorter side.
    Q_PROPERTY(QVariantMap masks READ masks NOTIFY changed)
    // The outputs whose mask isn't Off.
    Q_PROPERTY(QStringList maskedRoles READ maskedRoles NOTIFY changed)
    // What the operator can set, by Size: {size, name, label, smallest, largest}. `name` is the size's key
    // in `masks`. The limits are in percent.
    Q_PROPERTY(QVariantList sizes READ sizes CONSTANT)

public:
    // The value is saved by name, so renumbering the enum doesn't change a saved mask.
    enum Shape { Off, Rectangle, RoundedRectangle, Ellipse };
    Q_ENUM(Shape)
    enum Size { Left, Right, Top, Bottom, Corner };
    Q_ENUM(Size)

    explicit OutputMasks(QObject *parent = nullptr);
    ~OutputMasks() override;

    static QStringList roles();
    static QVariantList sizes();
    QVariantMap masks() const;
    QStringList maskedRoles() const;

    // Each change shows at once. The mask is saved when the operator stops changing it for a moment, or
    // when this object is destroyed. Sizes are clamped to their limits and rounded to half a percent.
    // Off keeps the sizes for the next time the mask is on.
    Q_INVOKABLE void setShape(const QString &role, OutputMasks::Shape shape);
    Q_INVOKABLE void setSize(const QString &role, OutputMasks::Size size, double percent);
    // Sets the sides to 0 and the corner to its usual size. The shape doesn't change.
    Q_INVOKABLE void resetSizes(const QString &role);

signals:
    void changed();

private:
    using Sizes = std::array<double, 5>;   // by Size
    static Sizes usualSizes();

    struct Mask
    {
        Shape shape = Off;
        Sizes sizes = usualSizes();
        bool operator==(const Mask &) const = default;
    };

    static Mask savedMask(const QString &role);
    // Refuses an output that can't have a mask, and logs it.
    void change(const QString &role, const std::function<void(Mask &)> &edit);
    void save();

    QHash<QString, Mask> m_masks;
    QSet<QString> m_unsaved;
    QTimer m_saveSoon;
};

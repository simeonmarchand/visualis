#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

// The ticks along one ruler of the slide canvas (#406), in the same reference pixels as the canvas's
// X/Y/W/H readout. Tick n is at n * step. It has a label if n is a multiple of perLabel.
struct RulerTicks
{
    Q_GADGET
    QML_VALUE_TYPE(rulerTicks)
    Q_PROPERTY(double step MEMBER step)
    Q_PROPERTY(int perLabel MEMBER perLabel)
    Q_PROPERTY(int first MEMBER first)   // n of the first tick, negative before the slide's edge
    Q_PROPERTY(int count MEMBER count)

public:
    double step = 0;
    int perLabel = 1;
    int first = 0;
    int count = 0;

    friend bool operator==(const RulerTicks &, const RulerTicks &) = default;
};

class RulerScale : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Returns the ticks between `from` and `to`, which are in reference pixels. `scale` is the length
    // of a reference pixel in screen pixels. The spacing grows as the canvas zooms out, so labels
    // never overlap.
    Q_INVOKABLE static RulerTicks ticks(double scale, double from, double to);
};

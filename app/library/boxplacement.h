#pragma once

#include "template/boxgeometry.h"
#include "template/overrides.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

// The core's rules for where a box may be (#401), for the Box tab's fields.
class BoxPlacement : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Returns overrides::placementProperties.
    Q_PROPERTY(QStringList properties READ properties CONSTANT)

public:
    using QObject::QObject;

    QStringList properties() const { return visualis::overrides::placementProperties(); }
    // These return framePositions and largestFrameSize, as fractions of the output.
    Q_INVOKABLE static double minPosition(double size, double rotation) { return visualis::framePositions(size, rotation).min; }
    Q_INVOKABLE static double maxPosition(double size, double rotation) { return visualis::framePositions(size, rotation).max; }
    Q_INVOKABLE static double largestSize(double position, double rotation) { return visualis::largestFrameSize(position, rotation); }
};

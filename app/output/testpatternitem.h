#pragma once

#include "output/testpattern.h"

#include <QQuickPaintedItem>

// Draws `kind` over an area of `pixels`, in the painter's own units. The Identify pattern shows
// `outputName` and `displayName` with the size.
void drawTestPattern(QPainter *painter, QSize pixels, TestPattern::Kind kind, const QString &outputName = {},
                     const QString &displayName = {});

// A test pattern (#426), drawn in the display's own pixels whatever the display's scale, so a 1 px
// line is one pixel wide.
class TestPatternItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(TestPattern::Kind kind MEMBER m_kind NOTIFY changed)
    Q_PROPERTY(QString outputName MEMBER m_outputName NOTIFY changed)
    Q_PROPERTY(QString displayName MEMBER m_displayName NOTIFY changed)

public:
    explicit TestPatternItem(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

signals:
    void changed();

private:
    TestPattern::Kind m_kind = TestPattern::None;
    QString m_outputName;
    QString m_displayName;
};

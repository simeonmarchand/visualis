#include "output/testpatternitem.h"

#include <QFontMetricsF>
#include <QPainter>

#include <array>

namespace {

// The color of the grid's edge, corner and side marks. A missing mark means the display crops the picture.
const QColor kEdgeColor(Qt::yellow);

// Returns where part `i` of `count` equal parts of `length` starts. There is no gap between parts.
int partStart(int length, int i, int count)
{
    return int(qint64(length) * i / count);
}

QFont fontOf(int pixelSize)
{
    QFont font;
    font.setPixelSize(qMax(1, pixelSize));
    return font;
}

// Draws one centered line in `area`. The text is smaller than `pixelSize` if it would be too wide.
void drawLine(QPainter *p, const QRect &area, int pixelSize, const QString &text)
{
    QFont font = fontOf(pixelSize);
    if (const qreal width = QFontMetricsF(font).horizontalAdvance(text); width > area.width())
        font = fontOf(int(pixelSize * area.width() / width));
    p->setFont(font);
    p->drawText(area, Qt::AlignCenter | Qt::TextSingleLine, text);
}

void drawIdentify(QPainter *p, QSize px, const QString &output, const QString &display)
{
    const int w = px.width(), h = px.height();
    p->fillRect(QRect({}, px), Qt::black);
    p->setPen(Qt::white);
    const int margin = w / 20;
    const auto row = [&](int from, int to) { return QRect(margin, h * from / 100, w - 2 * margin, h * (to - from) / 100); };
    drawLine(p, row(20, 48), h / 5, output);
    drawLine(p, row(50, 64), h / 11, display);
    drawLine(p, row(66, 80), h / 11, QStringLiteral("%1 × %2").arg(w).arg(h));
}

// Draws text in sizes from large to small. The black behind it keeps the grid's lines out of the text.
void drawSizes(QPainter *p, const QRect &box)
{
    p->fillRect(box, Qt::black);
    p->setPen(Qt::white);
    int y = box.top();
    for (const int share : {40, 26, 20, 14}) {   // percent of the box's height
        const QRect line(box.left(), y, box.width(), box.height() * share / 100);
        drawLine(p, line, line.height() * 7 / 10, share == 40 ? QStringLiteral("Focus") : QStringLiteral("Sharp text 0123456789"));
        y += line.height();
    }
}

void drawFocusGrid(QPainter *p, QSize px)
{
    const int w = px.width(), h = px.height();
    const int cell = qMax(8, qMin(w, h) / 18);
    p->fillRect(QRect({}, px), Qt::black);
    // Draw from the center out, so the grid is the same on both sides.
    for (int x = w / 2 % cell; x < w; x += cell)
        p->fillRect(x, 0, 1, h, Qt::white);
    for (int y = h / 2 % cell; y < h; y += cell)
        p->fillRect(0, y, w, 1, Qt::white);

    // Draw text in the center and near each corner, because a projector can be sharp in only one.
    const QSize box(cell * 5, cell * 3);
    drawSizes(p, QRect(QPoint(w / 2 - box.width() / 2, h / 2 - box.height() / 2), box));
    const int left = cell * 3 / 2, top = cell * 3 / 2;
    const int right = w - left - box.width(), bottom = h - top - box.height();
    for (const QPoint corner : {QPoint(left, top), QPoint(right, top), QPoint(left, bottom), QPoint(right, bottom)})
        drawSizes(p, QRect(corner, box));

    // If this circle looks oval, the display has the wrong aspect ratio.
    const qreal radius = qMin(w, h) * 0.45;
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(Qt::cyan, qMax(3, cell / 15)));
    p->setBrush(Qt::NoBrush);
    p->drawEllipse(QPointF(w / 2.0, h / 2.0), radius, radius);
    p->setRenderHint(QPainter::Antialiasing, false);

    // Draw the outermost pixels, thick corners, and an arrow to the middle of each side.
    p->fillRect(0, 0, w, 1, kEdgeColor);
    p->fillRect(0, h - 1, w, 1, kEdgeColor);
    p->fillRect(0, 0, 1, h, kEdgeColor);
    p->fillRect(w - 1, 0, 1, h, kEdgeColor);
    const int thick = qMax(5, cell / 8), length = cell * 3 / 2;
    for (const int x : {0, w - length}) {
        p->fillRect(x, 0, length, thick, kEdgeColor);
        p->fillRect(x, h - thick, length, thick, kEdgeColor);
    }
    for (const int y : {0, h - length}) {
        p->fillRect(0, y, thick, length, kEdgeColor);
        p->fillRect(w - thick, y, thick, length, kEdgeColor);
    }
    const int arrow = cell / 2;
    for (int i = 0; i < arrow; ++i) {   // one pixel wider each row in from the edge
        p->fillRect(w / 2 - i, i, 2 * i + 1, 1, kEdgeColor);
        p->fillRect(w / 2 - i, h - 1 - i, 2 * i + 1, 1, kEdgeColor);
        p->fillRect(i, h / 2 - i, 1, 2 * i + 1, kEdgeColor);
        p->fillRect(w - 1 - i, h / 2 - i, 1, 2 * i + 1, kEdgeColor);
    }
}

void drawColorBars(QPainter *p, QSize px)
{
    constexpr std::array colors{Qt::white, Qt::yellow, Qt::cyan, Qt::green, Qt::magenta, Qt::red, Qt::blue, Qt::black};
    const int count = int(colors.size());
    for (int i = 0; i < count; ++i) {
        const int x = partStart(px.width(), i, count);
        p->fillRect(x, 0, partStart(px.width(), i + 1, count) - x, px.height(), colors[size_t(i)]);
    }
}

void drawGraySteps(QPainter *p, QSize px)
{
    constexpr int kSteps = 11;   // 0% to 100% by tens
    for (int i = 0; i < kSteps; ++i) {
        const int x = partStart(px.width(), i, kSteps);
        const QRect step(x, 0, partStart(px.width(), i + 1, kSteps) - x, px.height());
        const int gray = qRound(255 * i / 10.0);
        p->fillRect(step, QColor(gray, gray, gray));
        p->setPen(i < 5 ? Qt::white : Qt::black);
        drawLine(p, QRect(x, px.height() * 88 / 100, step.width(), px.height() / 12), px.height() / 30,
                 QStringLiteral("%1%").arg(i * 10));
    }
}

} // namespace

void drawTestPattern(QPainter *painter, QSize pixels, TestPattern::Kind kind, const QString &outputName,
                     const QString &displayName)
{
    switch (kind) {
    case TestPattern::None: break;
    case TestPattern::Identify: drawIdentify(painter, pixels, outputName, displayName); break;
    case TestPattern::FocusGrid: drawFocusGrid(painter, pixels); break;
    case TestPattern::ColorBars: drawColorBars(painter, pixels); break;
    case TestPattern::GraySteps: drawGraySteps(painter, pixels); break;
    case TestPattern::White: painter->fillRect(QRect({}, pixels), Qt::white); break;
    }
}

TestPatternItem::TestPatternItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setOpaquePainting(true);
    setSmooth(false);   // each painted pixel is one display pixel
    connect(this, &TestPatternItem::changed, this, [this] { update(); });
}

void TestPatternItem::paint(QPainter *painter)
{
    // The scene graph scales the painter by the display's scale. Undo that to draw pixel for pixel.
    const qreal scale = painter->deviceTransform().m11();
    painter->save();
    painter->scale(1 / scale, 1 / scale);
    drawTestPattern(painter, (size() * scale).toSize(), m_kind, m_outputName, m_displayName);
    painter->restore();
}

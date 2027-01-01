#include "boxgeometry.h"

#include <QHash>
#include <QLoggingCategory>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <initializer_list>

Q_LOGGING_CATEGORY(lcBoxGeometry, "visualis.templates.boxes")

namespace visualis {

namespace {

// Dragging all four edges moves a frame. Dragging fewer edges resizes it.
constexpr Qt::Edges kAllEdges = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;
bool isResize(Qt::Edges edges) { return edges && edges != kAllEdges; }

// The tolerance for rounding errors. Fractions that add to 1 may round to slightly more than 1, and
// turning a box adds its own rounding error.
constexpr double kSlack = 1e-9;

} // namespace

BoxTurn boxTurn(double rotation, double aspect)
{
    if (rotation != 0 && aspect <= 0)
        qCWarning(lcBoxGeometry) << "a turned box can't be placed: no view has set outputAspect";
    return {rotation, aspect};
}

FrameRange framePositions(double size, double rotation)
{
    return rotation == 0 ? FrameRange{0.0, 1 - size} : FrameRange{-size / 2, 1 - size / 2};
}

double largestFrameSize(double position, double rotation)
{
    return rotation == 0 ? 1 - position : 1.0;
}

bool frameAllowed(const QRectF &frame, double rotation)
{
    const auto allowed = [rotation](double position, double size) {
        const FrameRange range = framePositions(size, rotation);
        return size <= 1 + kSlack && position >= range.min - kSlack && position <= range.max + kSlack;
    };
    return allowed(frame.x(), frame.width()) && allowed(frame.y(), frame.height());
}

namespace {

// Returns `position` moved the least distance into framePositions. `size` is at most 1.
double positionInRange(double position, double size, double rotation)
{
    const FrameRange range = framePositions(size, rotation);
    return std::clamp(position, range.min, range.max);
}

} // namespace

QRectF frameKeptOnOutput(const QRectF &frame, double rotation)
{
    if (frameAllowed(frame, rotation))
        return frame;
    const double w = std::min(frame.width(), 1.0), h = std::min(frame.height(), 1.0);
    return QRectF(positionInRange(frame.x(), w, rotation), positionInRange(frame.y(), h, rotation), w, h);
}

QRectF draggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta)
{
    if (edges == kAllEdges) {
        const double w = std::clamp(start.width(), kMinFrameSize, 1.0);
        const double h = std::clamp(start.height(), kMinFrameSize, 1.0);
        return QRectF(positionInRange(start.x() + delta.x(), w, 0), positionInRange(start.y() + delta.y(), h, 0), w, h);
    }
    // Each dragged edge moves separately and stops at the output's edge and at the minimum size.
    double left = start.left(), top = start.top(), right = start.right(), bottom = start.bottom();
    if (edges & Qt::LeftEdge)
        left = std::clamp(left + delta.x(), 0.0, std::max(0.0, right - kMinFrameSize));
    if (edges & Qt::RightEdge)
        right = std::clamp(right + delta.x(), std::min(1.0, left + kMinFrameSize), 1.0);
    if (edges & Qt::TopEdge)
        top = std::clamp(top + delta.y(), 0.0, std::max(0.0, bottom - kMinFrameSize));
    if (edges & Qt::BottomEdge)
        bottom = std::clamp(bottom + delta.y(), std::min(1.0, top + kMinFrameSize), 1.0);
    return QRectF(QPointF(left, top), QPointF(right, bottom));
}

SnappedFrame snappedDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                 double snapThresholdX, double snapThresholdY)
{
    QRectF r = draggedFrame(start, edges, delta);
    SnappedFrame out{r, false, false};
    const double threshX = snapThresholdX > 0.0 ? snapThresholdX : 0.0;
    const double threshY = snapThresholdY < 0.0 ? threshX : (snapThresholdY > 0.0 ? snapThresholdY : 0.0);
    if (threshX <= 0.0 && threshY <= 0.0)
        return out;

    if (edges == kAllEdges) {
        const double cx = r.x() + r.width() / 2.0;
        if (threshX > 0.0 && std::abs(cx - 0.5) <= threshX) {
            r.moveLeft(0.5 - r.width() / 2.0);
            out.snapX = true;
        }
        const double cy = r.y() + r.height() / 2.0;
        if (threshY > 0.0 && std::abs(cy - 0.5) <= threshY) {
            r.moveTop(0.5 - r.height() / 2.0);
            out.snapY = true;
        }
        out.frame = r;
        return out;
    }

    double left = r.left(), top = r.top(), right = r.right(), bottom = r.bottom();
    const bool dragLeft = (edges & Qt::LeftEdge) && !(edges & Qt::RightEdge);
    const bool dragRight = (edges & Qt::RightEdge) && !(edges & Qt::LeftEdge);
    const bool dragTop = (edges & Qt::TopEdge) && !(edges & Qt::BottomEdge);
    const bool dragBottom = (edges & Qt::BottomEdge) && !(edges & Qt::TopEdge);

    if (threshX > 0.0) {
        if (dragLeft) {
            const double targetLeft = 1.0 - right;
            if (targetLeft >= 0.0 && (right - targetLeft) >= kMinFrameSize
                && std::abs((left + right) / 2.0 - 0.5) <= threshX) {
                left = targetLeft;
                out.snapX = true;
            }
        } else if (dragRight) {
            const double targetRight = 1.0 - left;
            if (targetRight <= 1.0 && (targetRight - left) >= kMinFrameSize
                && std::abs((left + right) / 2.0 - 0.5) <= threshX) {
                right = targetRight;
                out.snapX = true;
            }
        }
    }
    if (threshY > 0.0) {
        if (dragTop) {
            const double targetTop = 1.0 - bottom;
            if (targetTop >= 0.0 && (bottom - targetTop) >= kMinFrameSize
                && std::abs((top + bottom) / 2.0 - 0.5) <= threshY) {
                top = targetTop;
                out.snapY = true;
            }
        } else if (dragBottom) {
            const double targetBottom = 1.0 - top;
            if (targetBottom <= 1.0 && (targetBottom - top) >= kMinFrameSize
                && std::abs((top + bottom) / 2.0 - 0.5) <= threshY) {
                bottom = targetBottom;
                out.snapY = true;
            }
        }
    }
    out.frame = QRectF(QPointF(left, top), QPointF(right, bottom));
    return out;
}

namespace {

// The point on one axis that stays fixed when aspectScaledFrame scales a frame, as a fraction of the
// frame's size along that axis. 0 fixes the start edge, 0.5 the center, and 1 the end edge.
constexpr double kHoldStart = 0.0, kHoldCenter = 0.5, kHoldEnd = 1.0;

// Returns a frame's size to scale by, which is never 0.
double scalable(double size) { return std::max(size, 1e-9); }

// Returns `scale` clamped for a frame `w` by `h`. The largest scale is `most`. The smallest leaves both
// sides at least kMinFrameSize, unless that is more than `most`.
double clampedScale(double scale, double w, double h, double most)
{
    return std::clamp(scale, std::min(most, std::max(kMinFrameSize / w, kMinFrameSize / h)), most);
}

// Returns the scale for a resize of `start` to `size` with its aspect ratio locked. Dragging a corner
// uses the side that changed more. Dragging a side uses that side's axis.
double aspectScale(const QRectF &start, const QSizeF &size, bool horizontal, bool vertical)
{
    const double sx = size.width() / scalable(start.width());
    const double sy = size.height() / scalable(start.height());
    return horizontal && vertical ? (std::abs(sx - 1) >= std::abs(sy - 1) ? sx : sy) : (horizontal ? sx : sy);
}

// Returns `start` scaled by `scale` on both axes, with the point at `holdX` and `holdY` fixed. The scale
// is clamped first. The smallest allowed scale leaves both sides at least kMinFrameSize, and the
// largest keeps the frame on the output.
QRectF aspectScaledFrame(const QRectF &start, double scale, double holdX, double holdY)
{
    // Returns the largest size along an axis that keeps the frame on the output with its point at `t` fixed.
    const auto room = [](double lo, double hi, double t) {
        const double p = lo + t * (hi - lo);
        return std::min(t > 0 ? p / t : 1.0, t < 1 ? (1 - p) / (1 - t) : 1.0);
    };
    const double w = scalable(start.width()), h = scalable(start.height());
    const double most = std::min(room(start.left(), start.right(), holdX) / w,
                                 room(start.top(), start.bottom(), holdY) / h);
    const double s = clampedScale(scale, w, h, most);
    const auto place = [](double lo, double hi, double size, double t) { return lo + t * (hi - lo) - t * size; };
    return QRectF(place(start.left(), start.right(), w * s, holdX), place(start.top(), start.bottom(), h * s, holdY),
                  w * s, h * s);
}

// Resizes `start` by `edges` and `delta` and keeps its aspect ratio.
QRectF aspectDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta)
{
    const QRectF free = draggedFrame(start, edges, delta);
    const bool horizontal = edges & (Qt::LeftEdge | Qt::RightEdge);
    const bool vertical = edges & (Qt::TopEdge | Qt::BottomEdge);
    const double scale = aspectScale(start, free.size(), horizontal, vertical);
    // The edge opposite the dragged edge stays fixed. When neither edge is dragged, the center stays fixed.
    const auto hold = [](bool startEdge, bool endEdge) {
        return startEdge ? kHoldEnd : (endEdge ? kHoldStart : kHoldCenter);
    };
    return aspectScaledFrame(start, scale, hold(edges & Qt::LeftEdge, edges & Qt::RightEdge),
                             hold(edges & Qt::TopEdge, edges & Qt::BottomEdge));
}

double round4(double v) { return std::round(v * 10000.0) / 10000.0; }
double round5(double v) { return std::round(v * 100000.0) / 100000.0 + 0.0; }   // no -0

// Returns `frame` rounded to 4 decimal places, kept on the output and no smaller than kMinFrameSize.
QRectF roundedOnOutput(const QRectF &frame)
{
    const double x = std::clamp(round4(frame.x()), 0.0, 1.0 - kMinFrameSize);
    const double y = std::clamp(round4(frame.y()), 0.0, 1.0 - kMinFrameSize);
    const double maxW = std::floor((1.0 - x) * 10000.0 + 1e-9) / 10000.0;
    const double maxH = std::floor((1.0 - y) * 10000.0 + 1e-9) / 10000.0;
    return QRectF(x, y, std::clamp(round4(frame.width()), kMinFrameSize, maxW),
                  std::clamp(round4(frame.height()), kMinFrameSize, maxH));
}

bool allFinite(std::initializer_list<double> values)
{
    return std::all_of(values.begin(), values.end(), [](double v) { return std::isfinite(v); });
}

// Returns whether a box can be placed with `turn`. Only a turned box needs the output's aspect ratio.
bool usable(const BoxTurn &turn)
{
    return turn.rotation == 0 || (allFinite({turn.rotation, turn.aspect}) && turn.aspect > 0);
}

// Returns `v` turned clockwise by `degrees`, on an output where y points down. Both axes must use the
// same unit.
QPointF turnedBy(QPointF v, double degrees)
{
    const double c = std::cos(qDegreesToRadians(degrees)), s = std::sin(qDegreesToRadians(degrees));
    return {v.x() * c - v.y() * s, v.x() * s + v.y() * c};
}

// Returns the frame of a box of `size` around `center`, turned by `rotation`. The size and the center are
// kept in range. The size is rounded to 4 decimal places and the position to 5, so the center is stored
// exactly. With 4 places for the position, half of an odd size would round the same way each time, and
// holding down a size button would move the box across the output.
QRectF turnedFrame(QPointF center, QSizeF size, double rotation)
{
    const double w = std::clamp(round4(size.width()), kMinFrameSize, 1.0);
    const double h = std::clamp(round4(size.height()), kMinFrameSize, 1.0);
    return QRectF(round5(positionInRange(center.x() - w / 2, w, rotation)),
                  round5(positionInRange(center.y() - h / 2, h, rotation)), w, h);
}

// Returns `size` scaled by `scale`, clamped so that both sides are at least kMinFrameSize and at most
// the whole output.
QSizeF aspectScaledSize(const QSizeF &size, double scale)
{
    const double w = scalable(size.width()), h = scalable(size.height());
    return QSizeF(w, h) * clampedScale(scale, w, h, std::min(1 / w, 1 / h));
}

// Resizes a turned box by `edges`, with the opposite corner or side fixed on the output.
QRectF turnedResize(const QRectF &start, Qt::Edges edges, QPointF delta, bool keepAspect, const BoxTurn &turn)
{
    // The direction each axis grows in. It is 1 at the end edge, -1 at the start edge, and 0 when neither is
    // dragged.
    const int growX = int(edges.testFlag(Qt::RightEdge)) - int(edges.testFlag(Qt::LeftEdge));
    const int growY = int(edges.testFlag(Qt::BottomEdge)) - int(edges.testFlag(Qt::TopEdge));
    // The drag along the box's own sides. It is in units of the output's height, so turning it doesn't
    // change its length.
    const QPointF along = turnedBy({delta.x() * turn.aspect, delta.y()}, -turn.rotation);
    QSizeF size(std::clamp(start.width() + growX * along.x() / turn.aspect, kMinFrameSize, 1.0),
                std::clamp(start.height() + growY * along.y(), kMinFrameSize, 1.0));
    if (keepAspect)
        size = aspectScaledSize(start.size(), aspectScale(start, size, growX, growY));
    const QSizeF grown = size - start.size();
    const QPointF moved = turnedBy({growX * grown.width() * turn.aspect / 2, growY * grown.height() / 2}, turn.rotation);
    const QPointF shift(moved.x() / turn.aspect, moved.y());
    // How much of the resize fits before the center leaves the output. Clamping the center instead
    // would move the fixed corner. When a box is resized along the output's edge, only rounding error
    // moves its center across that edge, and kSlack ignores that error.
    double part = 1.0;
    for (const auto &[from, by] : {std::pair(start.center().x(), shift.x()), std::pair(start.center().y(), shift.y())}) {
        if (from + by > 1 + kSlack)
            part = std::min(part, (1 - from) / by);
        else if (from + by < -kSlack)
            part = std::min(part, -from / by);
    }
    part = std::max(part, 0.0);
    return turnedFrame(start.center() + shift * part, start.size() + grown * part, turn.rotation);
}

} // namespace

std::optional<SnappedFrame> canvasDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                               bool snap, double snapThresholdX, double snapThresholdY,
                                               bool keepAspect, const BoxTurn &turn)
{
    if (!allFinite({start.x(), start.y(), start.width(), start.height(), delta.x(), delta.y()}) || !usable(turn))
        return std::nullopt;
    const double threshX = !snap ? 0.0
        : (std::isfinite(snapThresholdX) && snapThresholdX >= 0.0 ? snapThresholdX : kCenterSnapThreshold);
    const double threshY = !snap ? 0.0
        : (std::isfinite(snapThresholdY) && snapThresholdY >= 0.0 ? snapThresholdY : threshX);
    SnappedFrame res;
    if (turn.rotation != 0) {
        if (isResize(edges)) {
            res.frame = turnedResize(start, edges, delta, keepAspect, turn);
            return res;
        }
        QPointF center = start.center() + delta;
        res.snapX = threshX > 0.0 && std::abs(center.x() - 0.5) <= threshX;
        res.snapY = threshY > 0.0 && std::abs(center.y() - 0.5) <= threshY;
        if (res.snapX)
            center.setX(0.5);
        if (res.snapY)
            center.setY(0.5);
        res.frame = turnedFrame(center, start.size(), turn.rotation);
        return res;
    }
    if (keepAspect && isResize(edges)) {
        res.frame = aspectDraggedFrame(start, edges, delta);
    } else {
        res = snappedDraggedFrame(start, edges, delta, threshX, threshY);
    }
    res.frame = roundedOnOutput(res.frame);
    return res;
}

std::optional<QRectF> resizedFrame(const QRectF &frame, Qt::Orientation orientation, double size, bool keepAspect,
                                   double rotation)
{
    if (!allFinite({frame.x(), frame.y(), frame.width(), frame.height(), size, rotation}))
        return std::nullopt;
    const bool horizontal = orientation == Qt::Horizontal;
    const double scale = size / scalable(horizontal ? frame.width() : frame.height());
    if (rotation != 0) {
        const QSizeF asked = horizontal ? QSizeF(size, frame.height()) : QSizeF(frame.width(), size);
        return turnedFrame(frame.center(), keepAspect ? aspectScaledSize(frame.size(), scale) : asked, rotation);
    }
    if (keepAspect) {
        return roundedOnOutput(aspectScaledFrame(frame, scale, kHoldStart, kHoldStart));
    }
    QRectF out = frame;
    if (horizontal)
        out.setWidth(size);
    else
        out.setHeight(size);
    return roundedOnOutput(out);
}

std::optional<FrameAlign> frameAlignFromName(const QString &name)
{
    static const QHash<QString, FrameAlign> names = {
        {QStringLiteral("left"), FrameAlign::Left},       {QStringLiteral("centerH"), FrameAlign::CenterH},
        {QStringLiteral("right"), FrameAlign::Right},     {QStringLiteral("top"), FrameAlign::Top},
        {QStringLiteral("centerV"), FrameAlign::CenterV}, {QStringLiteral("bottom"), FrameAlign::Bottom},
    };
    const auto it = names.constFind(name);
    return it == names.cend() ? std::nullopt : std::optional(*it);
}

bool isHorizontal(FrameAlign align)
{
    return align == FrameAlign::Left || align == FrameAlign::CenterH || align == FrameAlign::Right;
}

QRectF freeFrameNear(const QRectF &frame, double rotation, const QList<QRectF> &taken)
{
    constexpr double kStep = 0.02;      // about 38 px across and 22 px down at 1920x1080
    constexpr double kSame = 0.001;     // two frames this close look like one
    struct Axis {
        double start;
        FrameRange range;
        double step;   // right or down if there's room for it, else left or up, else toward the side with more room
        double at(int steps) const { return steps == 0 ? start : std::clamp(round5(start + steps * step), range.min, range.max); }
    };
    const auto axis = [rotation](double start, double size) {
        const FrameRange range = framePositions(size, rotation);
        const double after = range.max - start, before = start - range.min;
        const bool forward = after >= kStep - kSlack || (before < kStep - kSlack && after > before);
        return Axis{start, range, forward ? kStep : -kStep};
    };
    const auto isTaken = [&taken](const QRectF &f) {
        return std::ranges::any_of(taken, [&f](const QRectF &t) {
            return std::abs(t.x() - f.x()) < kSame && std::abs(t.y() - f.y()) < kSame
                && std::abs(t.width() - f.width()) < kSame && std::abs(t.height() - f.height()) < kSame;
        });
    };
    Axis x = axis(frame.x(), frame.width()), y = axis(frame.y(), frame.height());
    for (const int way : {1, -1}) {   // the other way only when this one is full
        QPointF last;
        for (int steps = 0;; ++steps) {
            const QPointF to(x.at(way * steps), y.at(way * steps));
            if (const QRectF moved(to, frame.size()); !isTaken(moved))
                return moved;
            if (steps > 0 && to.x() == last.x() && to.y() == last.y())
                break;   // both axes are at the edge
            last = to;
        }
    }
    return frame;
}

QRectF alignedFrame(const QRectF &frame, FrameAlign align, double safeX, double safeY, const BoxTurn &turn)
{
    if (!usable(turn))
        return frame;
    const bool horizontal = isHorizontal(align);
    const bool upright = turn.rotation == 0;
    const double size = std::clamp(horizontal ? frame.width() : frame.height(), 0.0, 1.0);
    // The size of the box as drawn. For a turned box, that is the upright rectangle around it.
    double drawn = size;
    if (!upright) {
        const double c = std::abs(std::cos(qDegreesToRadians(turn.rotation)));
        const double s = std::abs(std::sin(qDegreesToRadians(turn.rotation)));
        drawn = horizontal ? frame.width() * c + frame.height() * s / turn.aspect
                           : frame.width() * turn.aspect * s + frame.height() * c;
    }
    const double safe = horizontal ? safeX : safeY;
    const double margin = drawn <= 1.0 - 2 * safe + 1e-9 ? safe : 0.0;
    double next = 0.5 - drawn / 2.0;
    if (align == FrameAlign::Left || align == FrameAlign::Top)
        next = margin;
    else if (align == FrameAlign::Right || align == FrameAlign::Bottom)
        next = 1.0 - margin - drawn;
    next += (drawn - size) / 2.0;   // from the drawn box to its frame, which has the same center
    // A turned box's position has 5 decimal places, as in turnedFrame.
    next = positionInRange(upright ? round4(next) : round5(next), size, turn.rotation);
    QRectF out = frame;
    if (horizontal)
        out.moveLeft(next);
    else
        out.moveTop(next);
    return out;
}

} // namespace visualis

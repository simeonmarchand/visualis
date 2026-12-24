#include "template.h"
#include "templatejson.h"

#include <QLocale>
#include <QtMath>
#include <QTime>

#include <algorithm>
#include <cmath>

namespace visualis {

namespace {

const QStringList kKindNames = {"lyrics", "scripture", "title", "lower_third", "stage"};

// Dragging all four edges moves a frame. Dragging fewer edges resizes it.
constexpr Qt::Edges kAllEdges = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;
bool isResize(Qt::Edges edges) { return edges && edges != kAllEdges; }
const QStringList kCreditSlidesNames = {"none", "first", "last", "first_and_last"};
const QStringList kLowerThirdRouteNames = {"main", "livestream", "both"};
const QStringList kTransitionKindNames = {"cut", "fade", "dip", "push"};

// What each RegionSource is, in enum order. `dimsWhenCleared` is as in
// regionSourceDimsWhenCleared. A new box starts in the style of Default's box for `styleFrom`,
// or for its own source when `styleFrom` is Unknown (newStageRegion).
struct SourceInfo {
    RegionSource source;
    const char *name;
    const char *label;
    SourceLook look;
    bool dimsWhenCleared = false;
    RegionSource styleFrom = RegionSource::Unknown;
};
constexpr SourceInfo kSources[] = {
    {RegionSource::CurrentSlide, "current_slide", "Current slide", SourceLook::Wrapped, true},
    {RegionSource::CurrentSlideImage, "current_slide_image", "Current slide image", SourceLook::Line, true},
    {RegionSource::NextSlide, "next_slide", "Next slide", SourceLook::Wrapped},
    {RegionSource::NextSlideImage, "next_slide_image", "Next slide image", SourceLook::Line},
    {RegionSource::AudienceOutput, "audience_output", "Audience output", SourceLook::Line},
    {RegionSource::ItemTitle, "item_title", "Title", SourceLook::Line},
    {RegionSource::GroupName, "group_name", "Group", SourceLook::Pill},
    {RegionSource::NextSlideGroup, "next_slide_group", "Next slide group", SourceLook::Pill, false,
     RegionSource::GroupName},
    {RegionSource::NextArrangementGroup, "next_arrangement_group", "Next group in arrangement", SourceLook::Pill,
     false, RegionSource::GroupName},
    {RegionSource::Clock, "clock", "Clock", SourceLook::Line},
    {RegionSource::Timer, "timer", "Timer", SourceLook::Line},
    {RegionSource::VideoTimeLeft, "video_time_left", "Video time left", SourceLook::Line, false, RegionSource::Timer},
    {RegionSource::ItemTime, "item_time", "Item time", SourceLook::Line, false, RegionSource::Timer},
    {RegionSource::Notes, "notes", "Notes", SourceLook::Wrapped},
    {RegionSource::NextSlideNotes, "next_slide_notes", "Next slide notes", SourceLook::Wrapped},
    {RegionSource::Message, "message", "Message", SourceLook::Wrapped},
    {RegionSource::FixedText, "fixed_text", "Fixed text", SourceLook::Wrapped, false, RegionSource::ItemTitle},
};

constexpr bool inEnumOrder()
{
    for (int i = 0; i < int(std::size(kSources)); ++i) {
        if (int(kSources[i].source) != i)
            return false;
    }
    return std::size(kSources) == size_t(RegionSource::Unknown);
}
static_assert(inEnumOrder(), "kSources has one entry per RegionSource, in enum order");

const SourceInfo *sourceInfo(RegionSource source)
{
    return source == RegionSource::Unknown ? nullptr : &kSources[int(source)];
}

} // namespace

bool regionSourceDimsWhenCleared(RegionSource source)
{
    const SourceInfo *info = sourceInfo(source);
    return info && info->dimsWhenCleared;
}

int RegionStyle::horizontalAlignment() const
{
    switch (hAlign) {
    case HAlign::Left:    return Qt::AlignLeft;
    case HAlign::Center:  return Qt::AlignHCenter;
    case HAlign::Right:   return Qt::AlignRight;
    case HAlign::Justify: return Qt::AlignJustify;
    }
    return Qt::AlignHCenter;
}

int RegionStyle::verticalAlignment() const
{
    return vAlign == VAlign::Top ? Qt::AlignTop : vAlign == VAlign::Bottom ? Qt::AlignBottom : Qt::AlignVCenter;
}

int RegionStyle::fontCapitalization() const
{
    switch (capitalization) {
    case Capitalization::None:      return 0;   // QFont::MixedCase
    case Capitalization::AllCaps:   return 1;   // QFont::AllUppercase
    case Capitalization::TitleCase: return 4;   // QFont::Capitalize
    }
    return 0;
}

double RegionStyle::boxPadding() const
{
    return fill.enabled || (boxStroke.enabled && boxStroke.width > 0) ? fill.padding : 0.0;
}

void RegionStyle::setUpright()
{
    rotation = 0.0;
    flipH = flipV = false;
}

const TextRegion *Template::region(const QString &id) const
{
    for (const TextRegion &r : regions) {
        if (r.id == id)
            return &r;
    }
    return nullptr;
}

// Fractions that add to 1 may round just past it, and a turn has a rounding error of its own.
constexpr double kSlack = 1e-9;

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

// `position` moved the least distance into framePositions. `size` is at most 1.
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
    // Each dragged edge moves on its own, stopping at the output and at the minimum size.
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

// A frame's size to scale by, never 0.
double scalable(double size) { return std::max(size, 1e-9); }

// `scale` for a frame `w` by `h`, clamped. The smallest scale leaves both sides at least kMinFrameSize,
// unless that is more than `most`, the largest.
double clampedScale(double scale, double w, double h, double most)
{
    return std::clamp(scale, std::min(most, std::max(kMinFrameSize / w, kMinFrameSize / h)), most);
}

// The scale that a resize of `start` to `size` asks for with its aspect ratio locked. A corner takes the
// side that changed more. A side takes its own axis.
double aspectScale(const QRectF &start, const QSizeF &size, bool horizontal, bool vertical)
{
    const double sx = size.width() / scalable(start.width());
    const double sy = size.height() / scalable(start.height());
    return horizontal && vertical ? (std::abs(sx - 1) >= std::abs(sy - 1) ? sx : sy) : (horizontal ? sx : sy);
}

// `start` scaled by `scale` on both axes, with the point at `holdX` and `holdY` fixed. The scale is
// clamped first. The smallest allowed scale leaves both sides at least kMinFrameSize, and the
// largest keeps the frame on the output.
QRectF aspectScaledFrame(const QRectF &start, double scale, double holdX, double holdY)
{
    // The largest size along an axis that keeps the frame on the output with its point at `t` fixed.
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

// A resize of `start` by `edges` and `delta` that keeps its aspect ratio.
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

// `frame` rounded to 4 decimal places, kept on the output and no smaller than kMinFrameSize.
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

// Whether a box can be placed with `turn`. Only a turned one needs the output's shape.
bool usable(const BoxTurn &turn)
{
    return turn.rotation == 0 || (allFinite({turn.rotation, turn.aspect}) && turn.aspect > 0);
}

// `v` turned clockwise by `degrees`, on an output where y points down. Both axes must have one unit.
QPointF turnedBy(QPointF v, double degrees)
{
    const double c = std::cos(qDegreesToRadians(degrees)), s = std::sin(qDegreesToRadians(degrees));
    return {v.x() * c - v.y() * s, v.x() * s + v.y() * c};
}

// The frame of a box of `size` around `center`, turned by `rotation`, with both kept in range. The size
// is rounded to 4 decimal places and the position to 5, so the center is stored exactly. With 4, half of
// an odd size would round the same way each time, and a held size button would walk the box across the
// output.
QRectF turnedFrame(QPointF center, QSizeF size, double rotation)
{
    const double w = std::clamp(round4(size.width()), kMinFrameSize, 1.0);
    const double h = std::clamp(round4(size.height()), kMinFrameSize, 1.0);
    return QRectF(round5(positionInRange(center.x() - w / 2, w, rotation)),
                  round5(positionInRange(center.y() - h / 2, h, rotation)), w, h);
}

// `size` scaled by `scale`, clamped so that both sides stay from kMinFrameSize to the whole output.
QSizeF aspectScaledSize(const QSizeF &size, double scale)
{
    const double w = scalable(size.width()), h = scalable(size.height());
    return QSizeF(w, h) * clampedScale(scale, w, h, std::min(1 / w, 1 / h));
}

// A resize of a turned box by `edges`, with the opposite corner or side fixed on the output.
QRectF turnedResize(const QRectF &start, Qt::Edges edges, QPointF delta, bool keepAspect, const BoxTurn &turn)
{
    // Which way each axis grows: 1 at the end edge, -1 at the start edge, 0 when neither is dragged.
    const int growX = int(edges.testFlag(Qt::RightEdge)) - int(edges.testFlag(Qt::LeftEdge));
    const int growY = int(edges.testFlag(Qt::BottomEdge)) - int(edges.testFlag(Qt::TopEdge));
    // The drag along the box's own sides. In units of the output's height, a turn keeps lengths.
    const QPointF along = turnedBy({delta.x() * turn.aspect, delta.y()}, -turn.rotation);
    QSizeF size(std::clamp(start.width() + growX * along.x() / turn.aspect, kMinFrameSize, 1.0),
                std::clamp(start.height() + growY * along.y(), kMinFrameSize, 1.0));
    if (keepAspect)
        size = aspectScaledSize(start.size(), aspectScale(start, size, growX, growY));
    const QSizeF grown = size - start.size();
    const QPointF moved = turnedBy({growX * grown.width() * turn.aspect / 2, growY * grown.height() / 2}, turn.rotation);
    const QPointF shift(moved.x() / turn.aspect, moved.y());
    // How much of the resize fits before the center leaves the output. Clamping the center instead
    // would move the fixed corner. A resize along the edge moves the center across it only by rounding
    // error, which kSlack leaves out.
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

QRectF alignedFrame(const QRectF &frame, FrameAlign align, double safeX, double safeY, const BoxTurn &turn)
{
    if (!usable(turn))
        return frame;
    const bool horizontal = isHorizontal(align);
    const bool upright = turn.rotation == 0;
    const double size = std::clamp(horizontal ? frame.width() : frame.height(), 0.0, 1.0);
    // The size of the box as drawn, which for a turned box is the upright rectangle around it.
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
    // A turned box's position has 5 decimal places, as turnedFrame gives it.
    next = positionInRange(upright ? round4(next) : round5(next), size, turn.rotation);
    QRectF out = frame;
    if (horizontal)
        out.moveLeft(next);
    else
        out.moveTop(next);
    return out;
}

bool hasFixedSize(const RegionStyle &style)
{
    return std::abs(style.maxSize - style.minSize) < kFixedSizeTolerance;
}

std::optional<double> minSizeForTextSize(const RegionStyle &style, double maxSize, bool fixed)
{
    if (fixed || style.minSize > maxSize)
        return maxSize;
    return std::nullopt;
}

double shrinkToFitMinSize(double maxSize)
{
    return std::min(RegionStyle{}.minSize, std::max(0.01, maxSize - 0.005));
}

TextRegion *Template::region(const QString &id)
{
    // Goes through the non-const list, which detaches this copy from any copy sharing the list
    // before the box changes.
    const auto it = std::find_if(regions.begin(), regions.end(), [&id](const TextRegion &r) { return r.id == id; });
    return it == regions.end() ? nullptr : &*it;
}

QString templateKindName(TemplateKind kind)
{
    return kKindNames.value(int(kind));
}

QString regionSourceName(RegionSource source)
{
    const SourceInfo *info = sourceInfo(source);
    return info ? QString::fromLatin1(info->name) : QString();
}

QString regionSourceLabel(RegionSource source)
{
    const SourceInfo *info = sourceInfo(source);
    return info ? QString::fromLatin1(info->label) : QStringLiteral("Box");
}

RegionSource regionSourceFromName(const QString &name)
{
    for (int i = 0; i < int(std::size(kSources)); ++i) {
        if (name == QLatin1StringView(kSources[i].name))
            return RegionSource(i);
    }
    return RegionSource::Unknown;
}

SourceLook regionSourceLook(RegionSource source)
{
    const SourceInfo *info = sourceInfo(source);
    return info ? info->look : SourceLook::Line;
}

namespace {

const QRectF kNewBoxFrame(0.3, 0.4, 0.4, 0.2);   // mid-screen, where it's seen and easy to grab

} // namespace

TextRegion newStageRegion(RegionSource source)
{
    TextRegion r;
    r.source = source;
    r.id = regionSourceName(source);
    r.name = regionSourceLabel(source);
    const SourceInfo *info = sourceInfo(source);
    const RegionSource styleFrom = info && info->styleFrom != RegionSource::Unknown ? info->styleFrom : source;
    for (const TextRegion &d : builtInStageTemplate().regions) {
        if (d.source == styleFrom) {
            r.style = d.style;
            break;
        }
    }
    r.style.frame = kNewBoxFrame;
    if (source == RegionSource::FixedText)
        r.text = QStringLiteral("Text");
    return r;
}

TextRegion newRegion(const Template &tmpl, RegionSource source)
{
    if (tmpl.kind == TemplateKind::Stage)
        return newStageRegion(source);
    const TextRegion *main = tmpl.region(kMainRegionId);
    TextRegion r{QStringLiteral("text"), QStringLiteral("Text"), main ? main->style : RegionStyle{}, {},
                 RegionSource::FixedText};
    r.text = QStringLiteral("Text");
    r.style.frame = kNewBoxFrame;
    r.style.setUpright();
    r.style.maxSize = 0.05;
    r.style.minSize = std::min(r.style.minSize, r.style.maxSize);
    return r;
}

bool canShowSource(TemplateKind kind, RegionSource source)
{
    if (kind == TemplateKind::Stage)
        return source != RegionSource::Unknown;
    return source == RegionSource::FixedText;
}

bool isRequiredRegion(const Template &tmpl, const QString &id)
{
    return tmpl.kind != TemplateKind::Stage && id == kMainRegionId;
}

namespace {

// Whether `locale`'s short time format puts its AM/PM marker before the hour, as in "AP h:mm".
// Quoted text in the format isn't a marker.
bool amPmFirst(const QLocale &locale)
{
    bool quoted = false;
    for (const QChar c : locale.timeFormat(QLocale::ShortFormat)) {
        if (c == u'\'')
            quoted = !quoted;
        else if (!quoted && (c == u'a' || c == u'A'))
            return true;
        else if (!quoted && (c == u'h' || c == u'H'))
            return false;
    }
    return false;
}

} // namespace

QString formatClock(QTime time, const ClockFormat &format, const QLocale &locale)
{
    if (!time.isValid())
        return {};
    const QString pattern = format.seconds ? QStringLiteral("H:mm:ss") : QStringLiteral("H:mm");
    // ASCII digits in every locale, as Qt.formatTime drew the stage clock before #394.
    const QLocale digits = QLocale::c();
    if (!format.twelveHour)
        return digits.toString(time, pattern);
    // Use "H" for the 12-hour hour, because Qt's "h" is 12-hour only when the pattern has an AP
    // marker.
    const int hour = time.hour() % 12 == 0 ? 12 : time.hour() % 12;
    const QString clock = digits.toString(QTime(hour, time.minute(), time.second()), pattern);
    if (!format.amPm)
        return clock;
    const QString marker = time.hour() < 12 ? locale.amText() : locale.pmText();
    return amPmFirst(locale) ? marker + u' ' + clock : clock + u' ' + marker;
}

QString ClockFormat::format(const QDateTime &now) const
{
    return formatClock(now.time(), *this, QLocale());
}

QString creditSlidesName(CreditSlides slides)
{
    return kCreditSlidesNames.value(int(slides));
}

std::optional<CreditSlides> creditSlidesFromName(const QString &name)
{
    const qsizetype i = kCreditSlidesNames.indexOf(name);
    if (i < 0)
        return std::nullopt;
    return CreditSlides(i);
}

QString lowerThirdRouteName(LowerThirdRoute route)
{
    return kLowerThirdRouteNames.value(int(route));
}

std::optional<LowerThirdRoute> lowerThirdRouteFromName(const QString &name)
{
    const qsizetype i = kLowerThirdRouteNames.indexOf(name);
    if (i < 0)
        return std::nullopt;
    return LowerThirdRoute(i);
}

QString transitionKindName(TransitionKind kind)
{
    return kTransitionKindNames.value(int(kind));
}

std::optional<TransitionKind> transitionKindFromName(const QString &name)
{
    const qsizetype i = kTransitionKindNames.indexOf(name);
    if (i < 0)
        return std::nullopt;
    return TransitionKind(i);
}

TransitionMix transitionMix(TransitionKind kind, double progress, bool covers)
{
    const double t = std::clamp(progress, 0.0, 1.0);
    if (t >= 1)
        return {};
    switch (kind) {
    case TransitionKind::Cut:
        return {};
    case TransitionKind::Fade:
        return {t, covers ? 1 : 1 - t, 0, 0};
    case TransitionKind::Dip:
        return {std::max(0.0, 2 * t - 1), std::max(0.0, 1 - 2 * t), 0, 0};
    case TransitionKind::Push:
        return {1, 1, 1 - t, -t};
    }
    return {};
}

QString transitionText(const Transition &transition)
{
    QString kind = transition.kindName();
    kind[0] = kind[0].toUpper();
    return transition.kind == TransitionKind::Cut ? kind : QStringLiteral("%1 · %2 ms").arg(kind).arg(transition.ms);
}

Transition *Transitions::layer(const QString &name)
{
    return const_cast<Transition *>(std::as_const(*this).layer(name));
}

const Transition *Transitions::layer(const QString &name) const
{
    return name == QLatin1String("content") ? &content : name == QLatin1String("background") ? &background : nullptr;
}

std::optional<TemplateKind> templateKindFromName(const QString &name)
{
    const qsizetype i = kKindNames.indexOf(name);
    if (i < 0)
        return std::nullopt;
    return TemplateKind(i);
}

QUuid builtInLyricsTemplateId()
{
    return QUuid::fromString(QStringLiteral("749e037f-5f4b-40ca-ab87-6a3c56c84167"));
}

Template builtInLyricsTemplate()
{
    // The look Phase 1 shipped with, so nothing changed on screen when the outputs moved to
    // templates (#93).
    Template t;
    t.id = builtInLyricsTemplateId();
    t.name = QStringLiteral("Lyrics");
    t.kind = TemplateKind::Lyrics;
    t.safeAreaX = 0.06;
    t.safeAreaY = 0.08;
    t.transitions.content = {TransitionKind::Cut, 300};
    t.transitions.background = {TransitionKind::Cut, 600};
    t.revision = 1;

    RegionStyle s;
    s.frame = QRectF(t.safeAreaX, t.safeAreaY, 1 - 2 * t.safeAreaX, 1 - 2 * t.safeAreaY);
    s.fontFamily = QStringLiteral("Helvetica Neue");
    s.maxSize = 0.085;
    s.minSize = 0.035;
    s.weight = 600;   // Font.DemiBold
    s.color = QStringLiteral("#ffffff");
    s.hAlign = HAlign::Center;
    s.vAlign = VAlign::Center;
    s.lineHeight = 1.1;
    s.shadow = {true, QStringLiteral("#000000"), 0.85, 0.5, 0.003};
    s.outline = {QStringLiteral("#000000"), 0};
    t.regions << TextRegion{QStringLiteral("main"), QStringLiteral("Lyrics"), s, {}};
    return t;
}

QUuid builtInStageTemplateId()
{
    return QUuid::fromString(QStringLiteral("0d5f3a52-8c1e-4b7a-9f26-3e4c8a1b7d90"));
}

Template builtInStageTemplate()
{
    // Frames measured from the fixed layout it replaces, at 1920x1080 (#140). Its 3% margin is
    // of the height, so 0.016875 of a 16:9 width.
    Template t;
    t.id = builtInStageTemplateId();
    t.name = QStringLiteral("Default");
    t.kind = TemplateKind::Stage;
    t.revision = 1;
    const double margin = 0.016875;
    t.safeAreaX = margin;
    t.safeAreaY = 0.03;

    auto region = [&t](const QString &id, RegionSource source, QRectF frame, double maxSize,
                       double minSize, int weight, const QString &color, HAlign hAlign, VAlign vAlign) {
        RegionStyle s;
        s.frame = frame;
        s.maxSize = maxSize;
        s.minSize = minSize;
        s.weight = weight;
        s.color = color;
        s.hAlign = hAlign;
        s.vAlign = vAlign;
        TextRegion r{id, regionSourceLabel(source), s, {}};
        r.source = source;
        t.regions << r;
        return &t.regions.last().style;
    };
    const double width = 1 - 2 * margin;
    // The old header was one row: the title followed the group's pill. Frames can't follow a
    // label's width, so the title starts where it did after "Verse 1", and a longer label
    // shrinks to fit its frame. Group and title keep the platform's font, as they had.
    region("group", RegionSource::GroupName, {margin, 0.03, 0.115, 0.0743}, 0.05, 0.03, 700, "#ffffff",
           HAlign::Left, VAlign::Center)
        ->fontFamily.clear();
    region("title", RegionSource::ItemTitle, {0.140312, 0.03, 0.668229, 0.0743}, 0.045, 0.03, 400,
           "#9aa4b2", HAlign::Left, VAlign::Center)
        ->fontFamily.clear();
    region("clock", RegionSource::Clock, {0.81, 0.03, 1 - margin - 0.81, 0.0743}, 0.06, 0.04, 400, "#ffffff",
           HAlign::Right, VAlign::Center)
        ->fontFamily = QStringLiteral("Menlo");
    // Draws nothing until the operator starts a stage timer (#372). Then its fill covers the end of
    // a title long enough to reach it. That end is the slide's position, such as "3 / 8", so a title
    // over about 32 characters loses its position while a timer is up. Moving the title when a timer
    // starts would be worse.
    RegionStyle *timer = region("timer", RegionSource::Timer, {0.62, 0.03, 0.18, 0.0743}, 0.06, 0.04, 400, "#f2c94c",
                                HAlign::Right, VAlign::Center);
    timer->fontFamily = QStringLiteral("Menlo");
    timer->fill.enabled = true;
    timer->fill.color = QStringLiteral("#000000");
    timer->fill.opacity = 1;
    region("current", RegionSource::CurrentSlide, {margin, 0.12537, width, 0.533333}, 0.10, 0.025, 600,
           "#ffffff", HAlign::Left, VAlign::Top);
    region("next", RegionSource::NextSlide, {margin, 0.703148, width, 0.266667}, 0.07, 0.025, 600,
           "#e8b04a", HAlign::Left, VAlign::Top);
    // Draws nothing until the operator shows a stage message (#373). Then it covers the end of the
    // next slide. Its fill is one that no slide text has, so the people on stage notice it.
    RegionStyle *message = region("message", RegionSource::Message, {margin, 0.8, width, 0.17}, 0.10, 0.03, 700,
                                  "#ffffff", HAlign::Center, VAlign::Center);
    message->fill.enabled = true;
    message->fill.color = QStringLiteral("#b3261e");
    message->fill.opacity = 1;
    return t;
}

QUuid builtInScriptureTemplateId()
{
    return QUuid::fromString(QStringLiteral("5b0e6f8d-2c47-4d1a-b3e9-8a6c1f20d475"));
}

Template builtInScriptureTemplate()
{
    // Lyrics' look, so a reading sits beside the songs; prose reads better left-aligned.
    Template t = builtInLyricsTemplate();
    t.id = builtInScriptureTemplateId();
    t.name = QStringLiteral("Scripture");
    t.kind = TemplateKind::Scripture;
    const double width = 1 - 2 * t.safeAreaX;
    const double footer = 0.07;   // the reference and attribution row
    const double bottom = 1 - t.safeAreaY;

    RegionStyle &main = t.regions[0].style;
    main.frame = QRectF(t.safeAreaX, t.safeAreaY, width, bottom - footer - 0.02 - t.safeAreaY);
    main.maxSize = 0.07;
    main.minSize = 0.035;
    main.hAlign = HAlign::Left;
    t.regions[0].name = QStringLiteral("Passage");

    RegionStyle small = main;
    small.frame = QRectF(t.safeAreaX, bottom - footer, width / 2, footer);
    small.maxSize = 0.045;
    small.minSize = 0.025;
    small.vAlign = VAlign::Bottom;
    t.regions << TextRegion{QStringLiteral("reference"), QStringLiteral("Reference"), small, {}};
    small.frame.moveLeft(t.safeAreaX + width / 2);
    small.hAlign = HAlign::Right;
    small.weight = 400;
    small.maxSize = 0.035;
    small.minSize = 0.02;
    t.regions << TextRegion{QStringLiteral("attribution"), QStringLiteral("Attribution"), small, {}};
    return t;
}

QUuid builtInSideBySideScriptureTemplateId()
{
    return QUuid::fromString(QStringLiteral("0c6f3a52-91d4-4e8b-a7f1-3d2e9b84c160"));
}

Template builtInSideBySideScriptureTemplate()
{
    Template t = builtInScriptureTemplate();
    t.id = builtInSideBySideScriptureTemplateId();
    t.name = QStringLiteral("Scripture side by side");
    const double width = 1 - 2 * t.safeAreaX;
    const double gap = 0.03;
    const double column = (width - gap) / 2;

    // Half the width, so a little smaller to keep a few words to a line.
    TextRegion *main = t.region(QStringLiteral("main"));
    main->style.frame.setWidth(column);
    main->style.maxSize = 0.055;
    main->style.minSize = 0.03;
    TextRegion second = *main;
    second.id = QStringLiteral("main_2");
    second.name = QStringLiteral("Second passage");
    second.style.frame.moveLeft(t.safeAreaX + column + gap);

    // The footer in thirds: each attribution under its column, the reference between them.
    TextRegion *reference = t.region(QStringLiteral("reference"));
    TextRegion *attribution = t.region(QStringLiteral("attribution"));
    const double third = width / 3;
    attribution->style.frame.setLeft(t.safeAreaX);
    attribution->style.frame.setWidth(third);
    attribution->style.hAlign = HAlign::Left;
    reference->style.frame.setLeft(t.safeAreaX + third);
    reference->style.frame.setWidth(third);
    reference->style.hAlign = HAlign::Center;
    TextRegion secondAttribution = *attribution;
    secondAttribution.id = QStringLiteral("attribution_2");
    secondAttribution.name = QStringLiteral("Second attribution");
    secondAttribution.style.frame.moveLeft(t.safeAreaX + 2 * third);
    secondAttribution.style.hAlign = HAlign::Right;
    t.regions << second << secondAttribution;
    return t;
}

QUuid builtInTitleTemplateId()
{
    return QUuid::fromString(QStringLiteral("3a8d5e21-6b4f-4c9e-8d17-b2f0c64e9a53"));
}

Template builtInTitleTemplate()
{
    Template t = builtInLyricsTemplate();
    t.id = builtInTitleTemplateId();
    t.name = QStringLiteral("Title");
    t.kind = TemplateKind::Title;
    return t;
}

QUuid builtInLowerThirdTemplateId()
{
    return QUuid::fromString(QStringLiteral("8d4c7f20-3a5b-4e19-9c28-6f7a0b31e245"));
}

Template builtInLowerThirdTemplate()
{
    Template t = builtInLyricsTemplate();
    t.id = builtInLowerThirdTemplateId();
    t.name = QStringLiteral("Lower Third");
    t.kind = TemplateKind::LowerThird;
    t.background = {};
    t.regions[0].name = QStringLiteral("Lower Third");
    RegionStyle &main = t.regions[0].style;
    main.frame = QRectF(0.05, 0.78, 0.90, 0.16);
    main.maxSize = 0.055;
    main.minSize = 0.025;
    main.weight = 600;
    main.hAlign = HAlign::Left;
    main.vAlign = VAlign::Center;
    main.lineHeight = 1.1;
    main.fill = BoxFill{true, QStringLiteral("#111827"), 0.85, 0.015, 0.025};
    return t;
}

bool showsCredit(const Template &tmpl)
{
    return tmpl.kind == TemplateKind::Lyrics && tmpl.creditSlides != CreditSlides::None && tmpl.region(kCreditRegionId);
}

TextRegion creditRegion(const Template &tmpl)
{
    const double height = 0.12;   // three lines at the largest size, five at the smallest
    const TextRegion *main = tmpl.region(QStringLiteral("main"));
    RegionStyle s = main ? main->style : RegionStyle{};
    s.frame = QRectF(tmpl.safeAreaX, 1 - tmpl.safeAreaY - height, 1 - 2 * tmpl.safeAreaX, height);
    s.maxSize = 0.03;
    s.minSize = 0.016;
    s.weight = 400;
    s.vAlign = VAlign::Bottom;
    s.lineHeight = 1.0;
    s.fill = {};
    s.boxStroke = RegionStyle{}.boxStroke;
    s.boxShadow = RegionStyle{}.boxShadow;
    s.setUpright();
    return {kCreditRegionId, QStringLiteral("Credit"), s, {}};
}

QList<Template> builtInTemplates()
{
    return {builtInLyricsTemplate(), builtInScriptureTemplate(), builtInSideBySideScriptureTemplate(),
            builtInTitleTemplate(), builtInLowerThirdTemplate(), builtInStageTemplate()};
}

std::optional<Template> builtInTemplate(const QUuid &id)
{
    for (const Template &t : builtInTemplates()) {
        if (t.id == id)
            return t;
    }
    return std::nullopt;
}

bool isBuiltInTemplate(const QUuid &id)
{
    return builtInTemplate(id).has_value();
}

Template builtInTemplateFor(TemplateKind kind)
{
    switch (kind) {
    case TemplateKind::Stage:
        return builtInStageTemplate();
    case TemplateKind::Scripture:
        return builtInScriptureTemplate();
    case TemplateKind::Title:
        return builtInTitleTemplate();
    case TemplateKind::LowerThird:
        return builtInLowerThirdTemplate();
    default:
        return builtInLyricsTemplate();
    }
}

TemplateSet templateSet(const QList<Template> &stored)
{
    TemplateSet set;
    for (const Template &t : stored)
        set.insert(t.id, t);
    for (const Template &t : builtInTemplates())
        set.insert(t.id, t);
    return set;
}

TemplateChoice chooseStageTemplate(const TemplateSet &templates, const QString &saved)
{
    const Template builtIn = builtInStageTemplate();
    if (saved.isEmpty())
        return {builtIn, {}};
    auto fallBack = [&builtIn](const QString &why) {
        return TemplateChoice{builtIn, QStringLiteral("The stage's template %1, so it shows the built-in \"%2\" layout.")
                                           .arg(why, builtIn.name)};
    };
    const QUuid id = QUuid::fromString(saved);
    if (id.isNull())
        return fallBack(QStringLiteral("\"%1\" isn't a template id").arg(saved.left(40)));
    const auto found = templates.constFind(id);
    if (found == templates.cend())
        return fallBack(QStringLiteral("isn't in the library"));
    if (found->kind != TemplateKind::Stage)
        return fallBack(QStringLiteral("\"%1\" isn't a stage template").arg(found->name));
    if (std::none_of(found->regions.cbegin(), found->regions.cend(),
                     [](const TextRegion &r) { return r.source != RegionSource::Unknown; }))
        return fallBack(QStringLiteral("\"%1\" has nothing this version can draw").arg(found->name));
    return {*found, {}};
}

QUuid overrideTemplateId(const QJsonObject &overrides)
{
    return QUuid::fromString(overrides.value("template").toString());
}

BackgroundRef overrideBackground(const QJsonObject &overrides)
{
    return backgroundFromString(overrides.value("background").toString());
}

std::optional<RegionStyle> effectiveStyle(const Template &tmpl, const QString &regionId,
                                          const QList<QJsonObject> &layers, QStringList *warnings)
{
    const TextRegion *region = tmpl.region(regionId);
    if (!region)
        return std::nullopt;
    RegionStyle style = region->style;
    for (const QJsonObject &layer : layers) {
        const QJsonValue regions = layer.value("regions");
        if (regions.isUndefined())
            continue;
        if (!regions.isObject()) {
            if (warnings)
                *warnings << QStringLiteral("an override's \"regions\" isn't an object; ignored");
            continue;
        }
        const QJsonValue mine = regions.toObject().value(regionId);
        if (mine.isUndefined())
            continue;
        if (!mine.isObject()) {
            if (warnings)
                *warnings << QStringLiteral("the override of region \"%1\" isn't an object; ignored").arg(regionId);
            continue;
        }
        style = applyRegionProperties(style, mine.toObject(), QStringLiteral("override of \"%1\"").arg(regionId), warnings);
    }
    // Once, on the final style: an item's small maxSize followed by a slide's large one must not
    // leave minSize clamped by the item's.
    return enforceRegionConstraints(style, region->style, QStringLiteral("override of \"%1\"").arg(regionId), warnings);
}

std::optional<RegionStyle> effectiveStyle(const Template &tmpl, const QString &regionId,
                                          const QJsonObject &overrides, QStringList *warnings)
{
    return effectiveStyle(tmpl, regionId, QList<QJsonObject>{overrides}, warnings);
}

Transition effectiveTransition(const Transition &content, const QList<QJsonObject> &layers, QStringList *warnings)
{
    Transition t = content;
    for (const QJsonObject &layer : layers) {
        const QJsonValue mine = layer.value("transition");
        if (mine.isUndefined())
            continue;
        if (!mine.isObject()) {
            if (warnings)
                *warnings << QStringLiteral("an override's \"transition\" isn't an object; ignored");
            continue;
        }
        t = applyTransition(t, mine.toObject(), QStringLiteral("override's transition"), warnings);
    }
    return t;
}

bool sameContent(const Template &a, const Template &b)
{
    Template c = a;
    keepStoreFields(c, b);
    return c == b;
}

void keepStoreFields(Template &to, const Template &from)
{
    to.revision = from.revision;
    to.created = from.created;
    to.updated = from.updated;
}

} // namespace visualis

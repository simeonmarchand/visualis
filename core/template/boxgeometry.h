#pragma once

#include <QPointF>
#include <QRectF>
#include <QString>
#include <Qt>

#include <optional>

// Where a box may be on the output, and how the editors' drags, size fields and align buttons move it.
// Frames are RegionStyle::frame: the upright box, in fractions of the output's width and height.
namespace visualis {

// Where a box may be on one axis (#401): the smallest and largest x or y of its frame, for a frame
// `size` wide or high and no larger than the output. An upright box is all on the output. A turned box
// may stick out past the edge, but its center is on the output.
struct FrameRange {
    double min;
    double max;
};
FrameRange framePositions(double size, double rotation);
// The same rule for the size: the largest width or height of a frame whose x or y is `position`.
double largestFrameSize(double position, double rotation);
// Whether a box turned by `rotation` degrees can have `frame`: framePositions on both axes.
bool frameAllowed(const QRectF &frame, double rotation);
// `frame` moved the least distance that makes frameAllowed true. An allowed frame comes back unchanged.
QRectF frameKeptOnOutput(const QRectF &frame, double rotation);

// How a box is turned (#401), for the frame functions below. A rotation keeps its shape in pixels, not
// in fractions of the output, so they need the output's shape. An upright box ignores `aspect`. A
// turned box without one isn't moved, since a guess would put it in the wrong place.
struct BoxTurn {
    double rotation = 0.0;   // degrees clockwise
    double aspect = 0.0;     // the output's width / height; 0 is not known
};

// The smallest a frame can be dragged to, as a fraction of the output's width or height.
constexpr double kMinFrameSize = 0.05;
// Soft magnetic center-snap dead-zone as a fraction of output width/height (~13 px at 1920x1080).
constexpr double kCenterSnapThreshold = 0.007;
// `start` after dragging `edges` by `delta` (fractions of the output) in the template editor:
// all four edges move it, fewer resize it. It stays on the output and no smaller than
// kMinFrameSize, so a drag past the edge stops there.
QRectF draggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta);

// Result of draggedFrame with optional magnetic horizontal/vertical center snapping (#178).
struct SnappedFrame {
    QRectF frame;
    bool snapX = false;   // box horizontal center snapped to 0.50
    bool snapY = false;   // box vertical center snapped to 0.50
};
// Like draggedFrame, plus Photoshop-style center snapping when thresholds > 0.
// Pass `snapThresholdX <= 0` (e.g. while holding Option/Alt) to bypass snapping;
// omit `snapThresholdY` (or pass < 0) to reuse `snapThresholdX` for both axes.
SnappedFrame snappedDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                 double snapThresholdX = kCenterSnapThreshold,
                                 double snapThresholdY = -1.0);
// A drag as an editor's canvas sends it (#200), the same for every editor: with `snap`, the
// center snaps within each axis's threshold (one that isn't finite or is below zero takes
// the default; Y's, X's); without it, never. With `keepAspect` (#400), a resize keeps
// `start`'s aspect ratio and doesn't snap. Dragging a corner scales the frame by the side that moved
// more, with the opposite corner fixed. Dragging a side scales the frame with the opposite side
// fixed, and the other axis grows equally on both sides of the center. The frame is rounded to 4
// decimal places and kept on the output. Returns nullopt if any input isn't finite.
//
// `delta` is always along the output. A turned box (#401) resizes along its own sides, and the opposite
// corner or side stays where it is on the output. The resize doesn't snap, and it stops when the box's
// center reaches the output's edge. A turned box's x and y have 5 decimal places.
std::optional<SnappedFrame> canvasDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                               bool snap, double snapThresholdX, double snapThresholdY,
                                               bool keepAspect = false, const BoxTurn &turn = {});
// `frame` with its width or height set to `size`, as the Box tab's size fields set it (#400).
// Qt::Horizontal sets the width. The frame keeps its x and y. With `keepAspect`, the other side
// scales by the same factor. The result stays on the output, is no smaller than kMinFrameSize, and
// is rounded to 4 decimal places. A turned box (#401) keeps its center instead of its x and y.
// Returns nullopt if any input isn't finite.
std::optional<QRectF> resizedFrame(const QRectF &frame, Qt::Orientation orientation, double size, bool keepAspect,
                                   double rotation = 0.0);

// The Box align buttons (#390). Each one puts a box against one side of the safe area, or centers
// it on the output.
enum class FrameAlign { Left, CenterH, Right, Top, CenterV, Bottom };

// Parses "left", "centerH", "right", "top", "centerV" or "bottom". Returns nullopt for any other name.
std::optional<FrameAlign> frameAlignFromName(const QString &name);
// True when `align` moves a frame's x, left or right. False when it moves the frame's y, up or down.
bool isHorizontal(FrameAlign align);
// Returns `frame` moved by the Box align button `align`. For a side, the frame goes against that
// side of the safe area, which is `safeX` in from the left and right edges and `safeY` in from the
// top and bottom. A frame that doesn't fit inside the safe area goes against the output's edge
// instead. CenterH and CenterV center the frame on the output. Only one axis moves. The result is
// rounded to 4 decimal places and kept on the output. For a turned box (#401), what goes against the
// side is the rectangle around the box as it is drawn.
QRectF alignedFrame(const QRectF &frame, FrameAlign align, double safeX, double safeY, const BoxTurn &turn = {});

} // namespace visualis

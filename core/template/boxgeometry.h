#pragma once

#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <Qt>

#include <optional>

// Where a box may be on the output, and how the editors' drags, size fields and align buttons move it.
// Each frame is a RegionStyle::frame, which is the upright box in fractions of the output's width and
// height.
namespace visualis {

// Returns where a box may be on one axis (#401), as the smallest and largest x or y of its frame. `size`
// is the frame's width or height, and is no larger than the output. All of an upright box must be on the
// output. A turned box may stick out past the edge, but its center must be on the output.
struct FrameRange {
    double min;
    double max;
};
FrameRange framePositions(double size, double rotation);
// Applies the same rule to the size. Returns the largest width or height of a frame whose x or y is
// `position`.
double largestFrameSize(double position, double rotation);
// Returns whether framePositions allows `frame` on both axes for a box turned by `rotation` degrees.
bool frameAllowed(const QRectF &frame, double rotation);
// Returns `frame` moved the least distance that makes frameAllowed true. An allowed frame is unchanged.
QRectF frameKeptOnOutput(const QRectF &frame, double rotation);
// Returns the place for a copy of a box at `frame`, when other boxes are at the frames in `taken` (#642). If no box is at
// `frame`, it returns `frame`. Otherwise it returns the nearest free place in small steps right and down. On an axis
// without room for that, it steps left or up. The place is always one that framePositions allows. If there is no free
// place, as for a frame as large as the output, it returns `frame`.
QRectF freeFrameNear(const QRectF &frame, double rotation, const QList<QRectF> &taken);

// How a box is turned (#401), for the frame functions below. Turning a box keeps its shape in pixels, but
// not in fractions of the output, so these functions need the output's aspect ratio. An upright box
// ignores `aspect`. A turned box without one isn't moved, since a guess would put it in the wrong place.
struct BoxTurn {
    double rotation = 0.0;   // degrees clockwise
    double aspect = 0.0;     // the output's width / height; 0 is not known
};
// Returns the turn of a box in a template drawn at `aspect`. If the box is turned and the aspect isn't known, the
// box can't be placed, so this logs it.
BoxTurn boxTurn(double rotation, double aspect);

// The smallest size a frame can be dragged to, as a fraction of the output's width or height.
constexpr double kMinFrameSize = 0.05;
// The distance within which a drag snaps to the center, as a fraction of the output's width or height.
// It is about 13 px at 1920x1080.
constexpr double kCenterSnapThreshold = 0.007;
// Returns `start` after dragging `edges` by `delta` (fractions of the output) in the template editor.
// Dragging all four edges moves the frame, and dragging fewer resizes it. The frame stays on the output
// and no smaller than kMinFrameSize, so a drag past the edge stops there.
QRectF draggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta);

// The result of draggedFrame with optional horizontal/vertical center snapping (#178).
struct SnappedFrame {
    QRectF frame;
    bool snapX = false;   // box horizontal center snapped to 0.50
    bool snapY = false;   // box vertical center snapped to 0.50
};
// Does what draggedFrame does, and also snaps to the center as Photoshop does when thresholds > 0.
// Pass `snapThresholdX <= 0` (e.g. while holding Option/Alt) to turn off snapping.
// Omit `snapThresholdY` (or pass < 0) to use `snapThresholdX` for both axes.
SnappedFrame snappedDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                 double snapThresholdX = kCenterSnapThreshold,
                                 double snapThresholdY = -1.0);
// Applies a drag from an editor's canvas (#200). It works the same for every editor. With `snap`, the
// center snaps within each axis's threshold. If the X threshold isn't finite or is below zero, the
// default is used. If the Y threshold isn't finite or is below zero, X's is used. Without `snap`, the
// center never snaps.
// With `keepAspect` (#400), a resize keeps `start`'s aspect ratio and doesn't snap. Dragging a corner
// scales the frame by the side that moved more, with the opposite corner fixed. Dragging a side scales
// the frame with the opposite side fixed, and the other axis grows equally on both sides of the center.
// The frame is rounded to 4 decimal places and kept on the output. Returns nullopt if any input isn't
// finite.
//
// `delta` is always along the output's axes. A turned box (#401) resizes along its own sides, and the
// opposite corner or side stays where it is on the output. The resize doesn't snap, and it stops when the
// box's center reaches the output's edge. A turned box's x and y have 5 decimal places.
std::optional<SnappedFrame> canvasDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                               bool snap, double snapThresholdX, double snapThresholdY,
                                               bool keepAspect = false, const BoxTurn &turn = {});
// Returns `frame` with its width or height set to `size`, for the Box tab's size fields (#400).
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
// Returns true when `align` changes a frame's x, and false when it changes the frame's y.
bool isHorizontal(FrameAlign align);
// Returns `frame` moved by the Box align button `align`. For a side, the frame goes against that
// side of the safe area, which is `safeX` in from the left and right edges and `safeY` in from the
// top and bottom. A frame that doesn't fit inside the safe area goes against the output's edge
// instead. CenterH and CenterV center the frame on the output. Only one axis moves. The result is
// rounded to 4 decimal places and kept on the output. For a turned box (#401), the upright rectangle
// around the box as drawn goes against the side.
QRectF alignedFrame(const QRectF &frame, FrameAlign align, double safeX, double safeY, const BoxTurn &turn = {});

} // namespace visualis

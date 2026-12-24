pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A region's frame on an editor canvas (#200): drag inside to move it, one of 8 handles to
// resize it, with the center snap guides. Shared by the Theme editor and the slide canvas.
// It holds the drag itself: while one is under way it shows `preview`'s frame and changes
// nothing, and on release it calls `commit` once with the arguments the preview had, so the
// edit lands where the preview showed. A child of `artboard`. This item stays at the upright frame,
// and its border, handles and content turn with the box (#401).
Item {
    id: root

    // What frame fractions are of; this item's parent.
    required property Item artboard
    // The frame when no drag is under way, as fractions of `artboard`.
    property rect frame
    // The box's rotation, in degrees clockwise.
    property real turn: 0
    // (start, edges, dx, dy, snap, snapThresholdX, snapThresholdY, keepAspect) returning {frame, snapX, snapY},
    // changing nothing; an empty result is no drag (nothing editable).
    property var preview: null
    // Takes the same arguments as `preview` and makes the edit.
    property var commit: null
    // What a drag edits (slide, region, ...). A change while the mouse is down cancels it; a
    // refresh that leaves it the same doesn't.
    property string dragKey
    property bool snapEnabled: true
    // When true, a resize keeps the frame's aspect ratio (#400). Holding Shift while dragging also keeps it.
    property bool aspectLocked: false
    // In pixels, so a tiny frame can still be grabbed.
    property real minimumSize: 16
    property bool handlesVisible: true
    property bool moveEnabled: true
    property int moveCursor: Qt.SizeAllCursor
    property color accentColor: Theme.accent
    property color borderColor: accentColor
    property real borderWidth: 1
    property color fillColor: "transparent"
    default property alias content: turned.data

    readonly property int allEdges: Qt.LeftEdge | Qt.TopEdge | Qt.RightEdge | Qt.BottomEdge
    readonly property bool dragging: _shown !== null
    readonly property bool dragIsMove: dragging && _args[1] === allEdges
    readonly property bool snapX: dragging && !!_shown.snapX
    readonly property bool snapY: dragging && !!_shown.snapY
    readonly property rect dragStart: _dragStart
    // The frame drawn now: the preview mid-drag, `frame` otherwise.
    readonly property rect dragFrame: dragging ? _shown.frame : frame
    readonly property bool hovered: moveArea.containsMouse

    // About ~5 screen pixels on each axis, whatever the zoom or the output's shape.
    readonly property real snapThresholdX: Math.min(0.0085, Math.max(0.003, 5.0 / Math.max(1, artboard.width)))
    readonly property real snapThresholdY: Math.min(0.015, Math.max(0.005, 5.0 / Math.max(1, artboard.height)))

    // On a press, before the drag reads `frame` and `dragKey`: select what's pressed here.
    signal dragStarting()
    signal doubleClicked()

    property bool _pressed: false
    property rect _dragStart
    property string _startKey
    property point _pressAt
    // The preview showing, and the `preview` arguments it came from; null with none.
    property var _shown: null
    property var _args: null

    x: artboard.width * dragFrame.x
    y: artboard.height * dragFrame.y
    width: Math.max(minimumSize, artboard.width * dragFrame.width)
    height: Math.max(minimumSize, artboard.height * dragFrame.height)

    onDragKeyChanged: if (_pressed && dragKey !== _startKey) cancelDrag()

    // The press, moves and release of a drag; `area` is the item (x, y) is in. Positions are
    // taken in window coordinates, so a canvas that re-centres mid-drag doesn't move the frame.
    function beginDrag(area: Item, x: real, y: real) {
        root.dragStarting()
        _dragStart = frame
        _startKey = dragKey
        _pressAt = area.mapToItem(null, x, y)
        _pressed = true
    }

    function updateDrag(area: Item, x: real, y: real, edges: int, modifiers: int) {
        if (!_pressed)
            return
        const p = area.mapToItem(null, x, y)
        const dxPx = p.x - _pressAt.x
        const dyPx = p.y - _pressAt.y
        if (!dragging && Math.abs(dxPx) < 4 && Math.abs(dyPx) < 4)
            return
        const args = [_dragStart, edges, dxPx / artboard.width, dyPx / artboard.height,
                      snapEnabled && (modifiers & Qt.AltModifier) === 0, snapThresholdX, snapThresholdY,
                      aspectLocked || (modifiers & Qt.ShiftModifier) !== 0]
        const res = preview ? preview(...args) : null
        if (!res || res.frame === undefined)
            return
        _args = args
        _shown = res
    }

    function endDrag() {
        const args = dragging ? _args : null
        cancelDrag()
        if (args && commit)
            commit(...args)
    }

    // Returns the resize cursor nearest to `angle`, the direction a handle drags in, in degrees clockwise
    // from right.
    function resizeCursor(angle: real): int {
        const cursors = [Qt.SizeHorCursor, Qt.SizeFDiagCursor, Qt.SizeVerCursor, Qt.SizeBDiagCursor]
        return cursors[((Math.round(angle / 45) % 4) + 4) % 4]
    }

    // Escape, a switch to something else, a press taken away: the frame goes back, unedited.
    function cancelDrag() {
        _pressed = false
        _shown = null
        _args = null
    }

    // The center guides, across the whole canvas, while the frame is snapped to it.
    Rectangle {
        objectName: "snapGuideX"
        visible: root.dragging && root.snapX
        x: Math.round(root.artboard.width / 2) - root.x
        y: -root.y
        width: 1.5
        height: root.artboard.height
        color: root.accentColor
    }
    Rectangle {
        objectName: "snapGuideY"
        visible: root.dragging && root.snapY
        x: -root.x
        y: Math.round(root.artboard.height / 2) - root.y
        width: root.artboard.width
        height: 1.5
        color: root.accentColor
    }
    Rectangle {
        visible: root.dragging && root.snapX && root.snapY
        x: root.artboard.width / 2 - root.x - width / 2
        y: root.artboard.height / 2 - root.y - height / 2
        width: 7
        height: 7
        radius: 4
        color: root.accentColor
    }

    // This item holds everything that turns with the box. The guides above stay upright.
    Item {
        id: turned
        objectName: "turnedFrame"
        anchors.fill: parent
        rotation: root.turn

        Rectangle {
            anchors.fill: parent
            color: root.fillColor
            border.width: root.borderWidth
            border.color: root.borderColor
        }

        MouseArea {
            id: moveArea
            anchors.fill: parent
            enabled: root.moveEnabled
            hoverEnabled: true
            preventStealing: true
            cursorShape: root.moveCursor
            onPressed: mouse => root.beginDrag(moveArea, mouse.x, mouse.y)
            onPositionChanged: mouse => {
                if (pressed)
                    root.updateDrag(moveArea, mouse.x, mouse.y, root.allEdges, mouse.modifiers)
            }
            onReleased: root.endDrag()
            onCanceled: root.cancelDrag()
            onDoubleClicked: {
                root.cancelDrag()
                root.doubleClicked()
            }
        }

        // There are 4 corner handles and 4 edge midpoint handles.
        Repeater {
            model: [
                { name: "handle_nw", edges: Qt.LeftEdge | Qt.TopEdge, fx: 0, fy: 0, angle: 225 },
                { name: "handle_n",  edges: Qt.TopEdge, fx: 0.5, fy: 0, angle: 270 },
                { name: "handle_ne", edges: Qt.RightEdge | Qt.TopEdge, fx: 1, fy: 0, angle: 315 },
                { name: "handle_e",  edges: Qt.RightEdge, fx: 1, fy: 0.5, angle: 0 },
                { name: "handle_se", edges: Qt.RightEdge | Qt.BottomEdge, fx: 1, fy: 1, angle: 45 },
                { name: "handle_s",  edges: Qt.BottomEdge, fx: 0.5, fy: 1, angle: 90 },
                { name: "handle_sw", edges: Qt.LeftEdge | Qt.BottomEdge, fx: 0, fy: 1, angle: 135 },
                { name: "handle_w",  edges: Qt.LeftEdge, fx: 0, fy: 0.5, angle: 180 }
            ]
            delegate: Rectangle {
                id: handle
                required property var modelData
                objectName: modelData.name
                visible: root.handlesVisible
                width: 9
                height: 9
                x: root.width * modelData.fx - width / 2
                y: root.height * modelData.fy - height / 2
                color: Theme.textOnAccent
                border.width: 1.5
                border.color: root.accentColor

                MouseArea {
                    id: handleArea
                    anchors.fill: parent
                    anchors.margins: -4
                    preventStealing: true
                    cursorShape: root.resizeCursor(handle.modelData.angle + root.turn)
                    onPressed: mouse => root.beginDrag(handleArea, mouse.x, mouse.y)
                    onPositionChanged: mouse => {
                        if (pressed)
                            root.updateDrag(handleArea, mouse.x, mouse.y, handle.modelData.edges, mouse.modifiers)
                    }
                    onReleased: root.endDrag()
                    onCanceled: root.cancelDrag()
                }
            }
        }
    }
}

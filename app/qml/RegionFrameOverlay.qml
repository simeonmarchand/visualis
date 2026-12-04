pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A region's frame on an editor canvas (#200): drag inside to move it, one of 8 handles to
// resize it, with the center snap guides. Shared by the Theme editor and the slide canvas.
// It holds the drag itself: while one is under way it shows `preview`'s frame and changes
// nothing, and on release it signals dragCommitted once with the arguments the preview had,
// so the view's commit lands where the preview showed. A child of `artboard`.
Item {
    id: root

    // What frame fractions are of; this item's parent.
    required property Item artboard
    // The frame when no drag is under way, as fractions of `artboard`.
    property rect frame
    // (start, edges, dx, dy, snap, snapThresholdX, snapThresholdY) => {frame, snapX, snapY},
    // changing nothing; an empty result is no drag (nothing editable).
    property var preview: null
    // What a drag edits (slide, region, ...). A change while the mouse is down cancels it; a
    // refresh that leaves it the same doesn't.
    property string dragKey
    property bool snapEnabled: true
    // In pixels, so a tiny frame can still be grabbed.
    property real minimumSize: 16
    property bool handlesVisible: true
    property bool moveEnabled: true
    property int moveCursor: Qt.SizeAllCursor
    property color accentColor: Theme.accent
    property color borderColor: accentColor
    property real borderWidth: 1
    property color fillColor: "transparent"

    readonly property int allEdges: Qt.LeftEdge | Qt.TopEdge | Qt.RightEdge | Qt.BottomEdge
    readonly property bool dragging: _dragging
    readonly property bool dragIsMove: _dragging && _lastEdges === allEdges
    readonly property bool snapX: _snapX
    readonly property bool snapY: _snapY
    readonly property rect dragStart: _dragStart
    readonly property rect dragFrame: _dragFrame
    // The frame drawn now: the preview mid-drag, `frame` otherwise.
    readonly property rect shownFrame: _dragging ? _dragFrame : frame
    readonly property bool hovered: moveArea.containsMouse

    // About ~5 screen pixels on each axis, whatever the zoom or the output's shape.
    readonly property real snapThresholdX: Math.min(0.0085, Math.max(0.003, 5.0 / Math.max(1, artboard.width)))
    readonly property real snapThresholdY: Math.min(0.015, Math.max(0.005, 5.0 / Math.max(1, artboard.height)))

    // On a press, before the drag reads `frame` and `dragKey`: select what's pressed here.
    signal dragStarting()
    signal dragCommitted(rect start, int edges, real dx, real dy, bool snap, real snapThresholdX, real snapThresholdY)
    signal doubleClicked()

    property bool _pressed: false
    property bool _dragging: false
    property bool _snapX: false
    property bool _snapY: false
    property rect _dragStart
    property rect _dragFrame
    property string _startKey
    property point _pressAt
    property int _lastEdges: 0
    property real _lastDx: 0
    property real _lastDy: 0
    property bool _lastSnap: false
    property real _lastThresholdX: 0
    property real _lastThresholdY: 0

    x: artboard.width * shownFrame.x
    y: artboard.height * shownFrame.y
    width: Math.max(minimumSize, artboard.width * shownFrame.width)
    height: Math.max(minimumSize, artboard.height * shownFrame.height)

    onDragKeyChanged: if (_pressed && dragKey !== _startKey) cancelDrag()

    // `area` is the item (x, y) is in. Positions are taken in window coordinates, so a canvas
    // that re-centres mid-drag doesn't move the frame.
    function beginDrag(area: Item, x: real, y: real) {
        root.dragStarting()
        _dragStart = frame
        _dragFrame = frame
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
        if (!_dragging && Math.abs(dxPx) < 4 && Math.abs(dyPx) < 4)
            return
        const dx = dxPx / artboard.width
        const dy = dyPx / artboard.height
        const snap = snapEnabled && (modifiers & Qt.AltModifier) === 0
        const thresholdX = snapThresholdX
        const thresholdY = snapThresholdY
        const res = preview ? preview(_dragStart, edges, dx, dy, snap, thresholdX, thresholdY) : null
        if (!res || res.frame === undefined)
            return
        _lastEdges = edges
        _lastDx = dx
        _lastDy = dy
        _lastSnap = snap
        _lastThresholdX = thresholdX
        _lastThresholdY = thresholdY
        _dragFrame = res.frame
        _snapX = !!res.snapX
        _snapY = !!res.snapY
        _dragging = true
    }

    // Commits a drag that moved (on release), or drops it (Escape, a cancelled press).
    function endDrag(commit: bool) {
        const moved = _dragging
        _pressed = false
        _dragging = false
        _snapX = false
        _snapY = false
        if (commit && moved)
            root.dragCommitted(_dragStart, _lastEdges, _lastDx, _lastDy, _lastSnap, _lastThresholdX, _lastThresholdY)
    }

    function cancelDrag() {
        endDrag(false)
    }

    Rectangle {
        anchors.fill: parent
        color: root.fillColor
        border.width: root.borderWidth
        border.color: root.borderColor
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
        onReleased: root.endDrag(true)
        onCanceled: root.cancelDrag()
        onDoubleClicked: {
            root.cancelDrag()
            root.doubleClicked()
        }
    }

    // 4 corners and 4 edge midpoints.
    Repeater {
        model: [
            { name: "handle_nw", edges: Qt.LeftEdge | Qt.TopEdge, fx: 0, fy: 0, cursor: Qt.SizeFDiagCursor },
            { name: "handle_n",  edges: Qt.TopEdge, fx: 0.5, fy: 0, cursor: Qt.SizeVerCursor },
            { name: "handle_ne", edges: Qt.RightEdge | Qt.TopEdge, fx: 1, fy: 0, cursor: Qt.SizeBDiagCursor },
            { name: "handle_e",  edges: Qt.RightEdge, fx: 1, fy: 0.5, cursor: Qt.SizeHorCursor },
            { name: "handle_se", edges: Qt.RightEdge | Qt.BottomEdge, fx: 1, fy: 1, cursor: Qt.SizeFDiagCursor },
            { name: "handle_s",  edges: Qt.BottomEdge, fx: 0.5, fy: 1, cursor: Qt.SizeVerCursor },
            { name: "handle_sw", edges: Qt.LeftEdge | Qt.BottomEdge, fx: 0, fy: 1, cursor: Qt.SizeBDiagCursor },
            { name: "handle_w",  edges: Qt.LeftEdge, fx: 0, fy: 0.5, cursor: Qt.SizeHorCursor }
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
                cursorShape: handle.modelData.cursor
                onPressed: mouse => root.beginDrag(handleArea, mouse.x, mouse.y)
                onPositionChanged: mouse => {
                    if (pressed)
                        root.updateDrag(handleArea, mouse.x, mouse.y, handle.modelData.edges, mouse.modifiers)
                }
                onReleased: root.endDrag(true)
                onCanceled: root.cancelDrag()
            }
        }
    }
}

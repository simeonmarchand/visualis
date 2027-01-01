import QtQuick
import Visualis.Ui

// Something with a right-click menu, such as a tile, a row, or the empty space of a list (#570). Put one over it.
// The menu opens at the pointer when the right button goes down, and the target is marked until the menu
// closes. On macOS, Qt turns a Ctrl-click into a right-click. A MenuTarget leaves the left button, hover and the
// wheel to what's under it. Where targets overlap, the one on top gets the click.
Item {
    id: target

    // Names the thing, as DeleteTarget's key does. A list can rebuild or reuse the row while the menu is
    // open, and the mark stays on the row that shows the thing.
    required property string key
    // A function that sets the menu up for this thing and returns it. It returns null if there's no menu. It must
    // not change what's live, move anything or scroll.
    required property var menuFor
    // The menu is also about this one, as one of several selected.
    property bool alsoMarked: false
    // Where the mark goes. The sides have their own inset because a sidebar row's background is narrower than the row.
    property real markRadius: Theme.radiusSm
    property real markInset: 0
    property real markSideInset: markInset
    readonly property bool marked: alsoMarked || (key !== "" && RightClick.key === key)

    MouseArea {
        id: area
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        preventStealing: true   // a list must not scroll with it
        onPressed: mouse => {
            if (mouse.buttons !== Qt.RightButton)
                return   // the left button is down, and may be dragging something
            pressedAt = Qt.point(mouse.x, mouse.y)
            RightClick.open(target, mouse.x, mouse.y)
            slip.restart()
        }
        // As in Mac menus, the operator can press, drag to an item and let go. A hand that slips during a click
        // must not choose an item, so the button must have been held for a moment, and the pointer must have moved.
        // Near the window's edge the menu opens over the pointer, so a still hand would choose an item too.
        property point pressedAt
        function drags(mouse: MouseEvent): bool {
            return !slip.running && Math.hypot(mouse.x - pressedAt.x, mouse.y - pressedAt.y)
                >= Application.styleHints.startDragDistance
        }
        onPositionChanged: mouse => {
            if (drags(mouse))
                RightClick.dragTo(area.mapToItem(null, mouse.x, mouse.y))
        }
        onReleased: mouse => {
            if (drags(mouse))
                RightClick.dropAt(area.mapToItem(null, mouse.x, mouse.y))
        }
    }
    Timer {
        id: slip
        interval: Application.styleHints.mouseDoubleClickInterval
    }

    // An accent line with a light line inside it. The selected look is only the accent line, and the light line
    // also shows on a colored header and on a picture.
    Rectangle {
        objectName: "menuMark"
        visible: target.marked
        anchors.fill: parent
        anchors.margins: target.markInset
        anchors.leftMargin: target.markSideInset
        anchors.rightMargin: target.markSideInset
        radius: target.markRadius
        color: "transparent"
        border.width: 2
        border.color: Theme.accent

        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            radius: Math.max(0, parent.radius - 2)
            color: "transparent"
            border.width: 1
            border.color: Theme.textPrimary
        }
    }
}

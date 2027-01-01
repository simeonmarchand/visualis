import QtQuick
import Visualis.Ui

// Gives a tile, a row or the empty space of a list a right-click menu (#570). Put a MenuTarget over it.
// The menu opens at the pointer when the operator presses the right button. The target is marked until the menu
// closes. On macOS, Qt turns a Ctrl-click into a right-click. The left button, hover and the wheel still reach
// what's under a MenuTarget. Where targets overlap, the top one gets the click.
Item {
    id: target

    // Identifies what the menu is for, as DeleteTarget's key does. A list can rebuild or reuse the row while the
    // menu is open, and the mark stays on the row with this key.
    required property string key
    // A function that sets up the menu for this target and returns it, or returns null if there is no menu. It gets the
    // clicked point, in the target's coordinates. It must not change what's live, move anything or scroll.
    required property var menuFor
    // Whether this is one of several selected targets that the open menu is for.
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
            pressedAt = area.mapToItem(null, mouse.x, mouse.y)
            RightClick.open(target, mouse.x, mouse.y)
            slip.restart()
        }
        // As in Mac menus, the operator can press, drag to an item and let go. A small movement during a click must
        // not choose an item, so the operator must hold the button for a moment and move the pointer.
        // Near the window's edge the menu opens over the pointer, so without the move a long press would choose an item.
        property point pressedAt   // in the window, because a list can move the target under a still pointer
        function drags(at: point): bool {
            return !slip.running && Math.hypot(at.x - pressedAt.x, at.y - pressedAt.y)
                >= Application.styleHints.startDragDistance
        }
        onPositionChanged: mouse => {
            const at = area.mapToItem(null, mouse.x, mouse.y)
            if (drags(at))
                RightClick.dragTo(at)
        }
        onReleased: mouse => {
            const at = area.mapToItem(null, mouse.x, mouse.y)
            if (drags(at))
                RightClick.dropAt(at)
        }
    }
    Timer {
        id: slip
        interval: Application.styleHints.mouseDoubleClickInterval
    }

    // An accent line with a light line inside it. The selected look has only the accent line. The light line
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

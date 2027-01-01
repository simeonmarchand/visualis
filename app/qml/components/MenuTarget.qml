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

    // If this is on, a text field under the target gets the click, because the menu there is about the text. A
    // TextMenuTarget is over its own editor, so it turns this off.
    property bool textFirst: true
    // This is what the target covers, if that is more than its parent.
    property Item covers: parent

    MouseArea {
        id: area
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        preventStealing: true   // a list must not scroll with it
        onPressed: mouse => {
            if (mouse.buttons !== Qt.RightButton)
                return   // the left button is down, and may be dragging something
            if (target.textFirst && RightClick.isOverText(target, mouse.x, mouse.y)) {
                mouse.accepted = false
                return
            }
            RightClick.pressed(area.mapToItem(null, mouse.x, mouse.y))
            RightClick.open(target, mouse.x, mouse.y)
        }
        onPositionChanged: mouse => RightClick.moved(area.mapToItem(null, mouse.x, mouse.y))
        onReleased: mouse => RightClick.released(area.mapToItem(null, mouse.x, mouse.y))
    }

    MenuMark {
        visible: target.marked
        anchors.fill: parent
        anchors.margins: target.markInset
        anchors.leftMargin: target.markSideInset
        anchors.rightMargin: target.markSideInset
        radius: target.markRadius
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Something from the library dragged into the service (#99, #263). It fills the row or tile
// it drags: press and move lifts a copy that follows the pointer, and only a release drops
// it, so a cancelled drag adds nothing. Children style the copy; subtypes say what a drop
// adds in addAt, so ServicePane doesn't need to know what kinds there are.
Item {
    id: root

    default property alias ghostData: ghost.data
    property alias ghostWidth: ghost.width
    property alias ghostHeight: ghost.height
    property alias acceptedButtons: area.acceptedButtons
    readonly property bool dragging: area.drag.active

    signal pressed()
    signal clicked(var mouse)   // a press that didn't become a drag

    // Adds what's dragged to the open service before row `at`; true when it was added.
    function addAt(at: int): bool {
        return false
    }

    MouseArea {
        id: area
        anchors.fill: parent
        drag.target: ghost
        // Dropped where the pointer is: not the copy's middle, and not trailing it by the
        // drag threshold.
        drag.smoothed: false
        onPressed: mouse => {
            root.pressed()
            ghost.Drag.hotSpot = Qt.point(mouse.x, mouse.y)
        }
        onReleased: {
            if (drag.active)
                ghost.Drag.drop()
            ghost.x = 0
            ghost.y = 0
        }
        onCanceled: {
            ghost.x = 0
            ghost.y = 0
        }
        onClicked: mouse => root.clicked(mouse)
    }

    Rectangle {
        id: ghost
        width: root.width
        height: root.height
        visible: Drag.active
        opacity: 0.92
        radius: Theme.radiusSm
        color: Theme.bgElevated
        border.width: 1.5
        border.color: Theme.accent
        clip: true

        Drag.keys: ["application/x-visualis-library-item"]   // what a service's DropArea takes
        Drag.source: root
        Drag.active: area.drag.active
        // Above the panes while it moves, so the list's clip doesn't hide it.
        states: State {
            when: area.drag.active
            ParentChange {
                target: ghost
                parent: root.Window.contentItem
            }
        }
    }
}

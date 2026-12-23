pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// An item dragged from the library into the service (#99, #263). It fills the row or tile
// it drags. Pressing and moving creates a copy that follows the pointer. Only a release drops
// it, so a cancelled drag adds nothing. Children style the copy. Subtypes implement addAt to
// add their own kind of item, so ServicePane doesn't need to know the kinds.
Item {
    id: root

    default property alias ghostData: ghost.data
    property alias ghostWidth: ghost.width
    property alias ghostHeight: ghost.height
    property alias acceptedButtons: area.acceptedButtons
    readonly property bool dragging: area.drag.active
    readonly property bool down: area.pressed   // it takes the press from the row beneath

    signal pressed()
    signal clicked(var mouse)   // a press that didn't become a drag

    // Adds the dragged item to the open service before row `at`.
    function addAt(at: int) {}

    MouseArea {
        id: area
        anchors.fill: parent
        drag.target: ghost
        // The drop position is the pointer, not the copy's center, and it isn't offset by the
        // drag threshold.
        drag.smoothed: false
        onPressed: mouse => {
            root.pressed()
            // A copy narrower than its row starts under the pointer, not at the row's left end.
            ghost.x = mouse.x > ghost.width ? mouse.x - ghost.width / 2 : 0
            ghost.Drag.hotSpot = Qt.point(mouse.x - ghost.x, mouse.y)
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
        objectName: "libraryDragPicture"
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
        // Stays above the panes while it moves, so the list's clipping doesn't hide it.
        states: State {
            when: area.drag.active
            ParentChange {
                target: ghost
                parent: root.Window.contentItem
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// An output in a window (#424): a second view of an output, for a rehearsal or for checking a stage
// layout with no other display connected. The output itself, its display and its status don't change.
SideWindow {
    id: root
    required property string role
    readonly property real aspect: OutputController.aspects[role] ?? 16 / 9

    objectName: role + "InWindow"
    title: OutputController.role(role).title
    minimumWidth: 320
    minimumHeight: 180
    color: "black"

    // Opens the window in the output's shape, smaller than the operator window, or brings it to the front.
    function open() {
        if (!visible) {
            const share = 0.7
            width = Math.round(Math.min(operatorWindow.width, operatorWindow.height * aspect) * share)
            height = Math.round(width / aspect)
        }
        bringForward()
    }

    // The picture keeps the output's shape, with black around it. It loads only while the window is open,
    // because a background view takes video frames even while hidden.
    Loader {
        objectName: "outputInWindowPicture"
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height * root.aspect)
        height: Math.min(parent.height, parent.width / root.aspect)
        active: root.visible
        sourceComponent: OutputPicture {
            role: root.role
            displayName: "In a window"
        }
    }
}

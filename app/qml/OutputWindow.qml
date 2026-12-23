import QtQuick
import Visualis.Ui

// The window of an audience, stage or livestream output. It covers a whole display. OutputController
// places, shows, and hides it.
Window {
    id: root
    required property string role

    objectName: role + "Output"
    title: "Visualis " + role
    // Its own top-level window, not a child of the operator window (which would tie the two together).
    transientParent: null
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "black"
    visible: false

    OutputPicture {
        objectName: "outputPicture"
        anchors.fill: parent
        role: root.role
    }
}

import QtQuick
import Visualis.Ui

// An audience or stage output: a view of LiveState (plan 5.2) that owns no state of its
// own. OutputController places, shows, and hides it.
Window {
    id: root
    required property string role
    // The stage display shows text only (plan 5.5).
    readonly property bool showsBackground: role === "audience"

    objectName: role + "Output"
    title: "Visualis " + role
    // Its own top-level window, not a child of the operator window (which would tie the two together).
    transientParent: null
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "black"
    visible: false

    // Background layer: independent of the text, so slide changes never touch it. The stage
    // display shows text only, so it never asks for the background's frames.
    Loader {
        anchors.fill: parent
        active: root.showsBackground
        sourceComponent: BackgroundView { objectName: "background" }
    }

    AudienceLyrics {
        objectName: "audienceLyrics"
        anchors.fill: parent
        visible: root.role === "audience"
    }

    StageDisplay {
        objectName: "stageDisplay"
        anchors.fill: parent
        visible: root.role === "stage"
    }

    // Go to black or go to logo (#360). The cover is live state, so the next slide uncovers it.
    // It applies to the audience output only. The stage display keeps showing the musicians the slide.
    LiveCover {
        objectName: "liveCover"
        anchors.fill: parent
        shown: root.role === "audience"
    }

    // When the output is off (#422), it cuts to black over everything, and the window stays on its display.
    Rectangle {
        objectName: "outputOff"
        anchors.fill: parent
        color: "black"
        visible: OutputController.turnedOff.includes(root.role)
    }
}

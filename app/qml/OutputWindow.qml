pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// An audience, stage or livestream output. It is a view of LiveState (plan 5.2) that owns no state
// of its own. OutputController places, shows, and hides it.
Window {
    id: root
    required property string role
    // The color it cuts to when it's turned off (#422).
    property color offColor: "black"

    objectName: role + "Output"
    title: "Visualis " + role
    // Its own top-level window, not a child of the operator window (which would tie the two together).
    transientParent: null
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "black"
    visible: false

    // Each role loads only its own view. A background view takes video frames even while hidden,
    // and the stage draws a background view only in a picture box (#392).
    Loader {
        anchors.fill: parent
        active: root.role === "audience"
        sourceComponent: SlideImage {
            mirrorsAudience: true
            liveBackground: true
        }
    }

    // What the people on stage see (plan 5.5). Go to black and go to logo don't cover it. It keeps
    // showing the slide to the musicians.
    Loader {
        anchors.fill: parent
        active: root.role === "stage"
        sourceComponent: StageDisplay { objectName: "stageDisplay" }
    }

    // The view the stream encoder captures (#386, plan 5.5).
    Loader {
        anchors.fill: parent
        active: root.role === "livestream"
        sourceComponent: LivestreamDisplay { objectName: "livestreamDisplay" }
    }

    // A test pattern (#426) covers everything the output draws, including black and the logo. They
    // stay on under it. The stage's audience mirror doesn't show the pattern.
    Loader {
        anchors.fill: parent
        active: TestPattern.coveredRoles.includes(root.role)
        sourceComponent: TestPatternItem {
            objectName: "testPattern"
            kind: TestPattern.kind
            outputName: OutputController.role(root.role).title
            displayName: Screen.name
        }
    }

    // When the output is off (#422), it cuts to offColor over everything, and the window stays on
    // its display.
    Rectangle {
        objectName: "outputOff"
        anchors.fill: parent
        color: root.offColor
        visible: OutputController.turnedOff.includes(root.role)
    }
}

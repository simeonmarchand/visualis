pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Everything one output shows, including a test pattern, its mask (#436), the color of an output that's
// off, and the performance statistics. The output's own window and the output in a window (#424) both
// draw it. It shows LiveState (plan 5.2) and has no state of its own.
Item {
    id: root
    required property string role
    // Where it's drawn, for the Identify test pattern.
    property string displayName: Screen.name
    // The color it cuts to when the output is off (#422). The livestream uses its own background color,
    // because black over a keyed stream would hide the camera (#386).
    readonly property color offColor: role === "livestream" ? LivestreamLook.backgroundColor : "black"

    // Whether a test pattern or the color of an output that's off hides the view.
    readonly property bool covered: testPattern.active || outputOff.visible

    // Works like SlideImage.textChanging().
    function textChanging(): bool {
        return (audienceView.item as SlideImage)?.textChanging()
               ?? (stageView.item as StageDisplay)?.textChanging()
               ?? (livestreamView.item as LivestreamDisplay)?.textChanging() ?? false
    }

    clip: true

    // Each role loads only its own view, because a background view takes video frames even while hidden.
    // The stage draws a background view only in a picture box (#392).
    Loader {
        id: audienceView
        anchors.fill: parent
        active: root.role === "audience"
        sourceComponent: SlideImage {
            mirrorsAudience: true
            liveBackground: true
            outputCovered: root.covered
        }
    }

    // The view for the people on stage (plan 5.5). Go to black and go to logo don't cover it, so the
    // musicians still see the slide.
    Loader {
        id: stageView
        anchors.fill: parent
        active: root.role === "stage"
        sourceComponent: StageDisplay {
            objectName: "stageDisplay"
            outputCovered: root.covered
        }
    }

    // The view the stream encoder captures (#386, plan 5.5).
    Loader {
        id: livestreamView
        anchors.fill: parent
        active: root.role === "livestream"
        sourceComponent: LivestreamDisplay {
            objectName: "livestreamDisplay"
            outputCovered: root.covered
        }
    }

    // A test pattern (#426) covers everything the output draws, including black and the logo, which stay
    // on under it. The stage's audience mirror doesn't show the pattern.
    Loader {
        id: testPattern
        anchors.fill: parent
        active: TestPattern.coveredRoles.includes(root.role)
        sourceComponent: TestPatternItem {
            objectName: "testPattern"
            kind: TestPattern.kind
            outputName: OutputController.role(root.role).title
            displayName: root.displayName
        }
    }

    // The mask (#436) covers everything the output draws. That includes a test pattern, so the operator
    // can line the mask up with one. An output without a mask has no item for it.
    Loader {
        anchors.fill: parent
        active: OutputMasks.maskedRoles.includes(root.role)
        sourceComponent: OutputMask {
            objectName: "outputMask"
            role: root.role
        }
    }

    // When the output is off (#422), offColor covers everything. The output's own window stays on its
    // display.
    Rectangle {
        id: outputOff
        objectName: "outputOff"
        anchors.fill: parent
        color: root.offColor
        visible: OutputController.turnedOff.includes(root.role)
    }

    // The performance statistics (#425) are on top of everything, even on an output that's off.
    Loader {
        anchors.fill: parent
        active: PerformanceStats.on
        sourceComponent: PerformancePanel {
            objectName: "performancePanel"
            picture: root
            textChanging: root.textChanging()
        }
    }
}

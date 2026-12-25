import QtQuick
import Visualis.Ui

// Draws a whole stage template at its own shape (#437), centered and as large as fits. The template's
// background color fills the space around it. A box is cut off at the layout's edge, as it is at the
// screen's edge. A template with no shape fills the view and is drawn unchanged.
Item {
    id: root

    property alias regions: view.regions
    property alias backgroundColor: view.backgroundColor
    // The width divided by the height to draw the layout at. 0 means it fills the view.
    property real layoutAspect: 0
    readonly property bool shaped: layoutAspect > 0

    property alias outputCovered: view.outputCovered

    // Works like SlideImage.textChanging().
    function textChanging(): bool { return view.textChanging() }

    Rectangle {
        anchors.fill: parent
        visible: root.shaped
        color: root.backgroundColor
    }

    StageView {
        id: view
        objectName: "stageView"
        // Round to whole pixels so text stays sharp.
        width: root.shaped ? Math.round(Math.min(root.width, root.height * root.layoutAspect)) : root.width
        height: root.shaped ? Math.round(Math.min(root.height, root.width / root.layoutAspect)) : root.height
        x: Math.round((root.width - width) / 2)
        y: Math.round((root.height - height) / 2)
        clip: root.shaped
    }
}

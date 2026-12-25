import QtQuick
import Visualis.Ui

// A stage template drawn whole at its own shape (#437), as large as fits and centered, with its background
// color around it. The layout's edge cuts a box off as the screen's edge does. A template with no shape
// fills the view, untouched.
Item {
    id: root

    property alias regions: view.regions
    property alias backgroundColor: view.backgroundColor
    // The width / height to draw the layout at; 0 fills the view.
    property real layoutAspect: 0
    readonly property bool shaped: layoutAspect > 0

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
        // Whole pixels, so text stays sharp.
        width: root.shaped ? Math.round(Math.min(root.width, root.height * root.layoutAspect)) : root.width
        height: root.shaped ? Math.round(Math.min(root.height, root.width / root.layoutAspect)) : root.height
        x: Math.round((root.width - width) / 2)
        y: Math.round((root.height - height) / 2)
        clip: root.shaped
    }
}

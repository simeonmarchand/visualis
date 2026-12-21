import QtQuick
import QtQuick.Controls
import Visualis.Ui

// An editor's three resizable panes (#554), used by Edit and Theme mode: the document's parts on
// the left, the canvas, and the inspector. Each pane's item sets `anchors.fill: parent`. The panes
// need 870 px between them, so a mode with an EditorSplit hides the sidebar and the right rail.
SplitView {
    id: split

    property alias leftPane: left.data
    property alias canvasPane: center.data
    property alias inspectorPane: right.data

    orientation: Qt.Horizontal

    handle: VSplitHandle {
        splitOrientation: Qt.Horizontal
    }

    Item {
        id: left
        SplitView.preferredWidth: 224
        SplitView.minimumWidth: 190
        SplitView.maximumWidth: 320
    }
    Item {
        id: center
        SplitView.fillWidth: true
        SplitView.minimumWidth: 380
    }
    Item {
        id: right
        SplitView.preferredWidth: 340
        SplitView.minimumWidth: 300
        SplitView.maximumWidth: 440
    }
}

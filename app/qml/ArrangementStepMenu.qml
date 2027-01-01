import QtQuick
import Visualis.Ui

// The right-click menu of a step in an arrangement's order (#571).
VMenu {
    id: root

    property int index: -1
    property var step: ({})   // as in ArrangementEditor.sequence
    required property int stepCount

    signal moveRequested(int to)
    signal removeRequested()

    VMenuItem {
        objectName: "moveStepLeft"
        text: "Move Left"
        enabled: root.index > 0
        onTriggered: root.moveRequested(root.index - 1)
    }
    VMenuItem {
        objectName: "moveStepRight"
        text: "Move Right"
        enabled: root.index < root.stepCount - 1
        onTriggered: root.moveRequested(root.index + 1)
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "removeStepItem"
        text: "Remove"
        onTriggered: root.removeRequested()
    }
}

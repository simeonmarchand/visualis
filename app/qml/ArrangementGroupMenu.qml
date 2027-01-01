import QtQuick
import Visualis.Ui

// The right-click menu of a group in the Arrangements bar (#571).
VMenu {
    id: root

    property var group: ({})   // as in ArrangementEditor.groups

    signal appendRequested()

    VMenuItem {
        objectName: "appendGroupItem"
        text: "Add to the End"
        onTriggered: root.appendRequested()
    }
}

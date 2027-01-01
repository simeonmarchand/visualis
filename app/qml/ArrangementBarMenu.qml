import QtQuick
import Visualis.Ui

// The right-click menu of the Arrangements bar (#571). Only an arrangement with a name can be changed here.
VMenu {
    id: root

    required property bool named   // whether the bar shows one
    required property bool isDefault

    signal createRequested()
    signal renameRequested()
    signal defaultRequested()
    signal resetRequested()
    signal deleteRequested()

    VMenuItem {
        objectName: "newArrangementItem"
        text: "New Arrangement…"
        onTriggered: root.createRequested()
    }
    VMenuItem {
        objectName: "renameArrangementItem"
        text: "Rename…"
        offered: root.named
        onTriggered: root.renameRequested()
    }
    VMenuItem {
        objectName: "defaultArrangementItem"
        text: "Set Default"
        offered: root.named
        enabled: !root.isDefault
        onTriggered: root.defaultRequested()
    }
    VMenuItem {
        objectName: "resetOrderItem"
        text: "Reset Order"
        offered: root.named
        onTriggered: root.resetRequested()
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "deleteArrangementItem"
        text: "Delete…"
        offered: root.named
        onTriggered: root.deleteRequested()
    }
}

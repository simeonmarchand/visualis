import QtQuick
import Visualis.Ui

// The right-click menu that copies a message or a row of a list (#573). Items declared in a CopyMenu come after the
// items here.
VMenu {
    id: root

    property string copied   // what Copy copies, as it was when the menu opened
    // A function that returns every row's text, or null if there is only the one.
    property var allText: null

    VMenuItem {
        objectName: "copyMenuCopy"
        text: "Copy"
        onTriggered: Clipboard.copy(root.copied)
    }
    VMenuItem {
        objectName: "copyMenuCopyAll"
        text: "Copy All"
        offered: root.allText !== null
        onTriggered: Clipboard.copy(root.allText())
    }
}

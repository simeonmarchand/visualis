import QtQuick
import Visualis.Ui

// This right-click menu copies a message or a row of a list (#573). Items declared in a CopyMenu come after the items
// here.
VMenu {
    id: root

    property string copied   // what Copy copies, as it was when the menu opened
    // This function returns every row's text. It is null if there is only one text to copy.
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

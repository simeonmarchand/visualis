import QtQuick
import Visualis.Ui

// The right-click menu of a text editor (#571), which is a TextEdit, TextArea, TextInput or TextField. Items declared
// in a TextMenu come after the items here. TextMenuTarget opens the menu.
VMenu {
    id: root

    required property var editor   // not an Item, whose type has none of the text properties
    minimumWidth: 170

    readonly property bool hasSelection: editor.selectionStart !== editor.selectionEnd
    // A password can't be copied.
    readonly property bool readable: (editor.echoMode ?? TextInput.Normal) === TextInput.Normal

    // The menu has the focus while it is open. An editor saves what was typed when it loses the focus, so the editor
    // gets the focus back before the text changes.
    function edit(change: var) {
        root.editor.forceActiveFocus(Qt.PopupFocusReason)
        change()
    }

    VMenuItem {
        objectName: "textMenuCut"
        text: "Cut"
        shortcutText: "\u2318X"
        enabled: root.hasSelection && root.readable && !root.editor.readOnly
        onTriggered: root.edit(() => root.editor.cut())
    }
    VMenuItem {
        objectName: "textMenuCopy"
        text: "Copy"
        shortcutText: "\u2318C"
        enabled: root.hasSelection && root.readable
        onTriggered: root.edit(() => root.editor.copy())
    }
    VMenuItem {
        objectName: "textMenuPaste"
        text: "Paste"
        shortcutText: "\u2318V"
        enabled: root.editor.canPaste
        onTriggered: root.edit(() => root.editor.paste())
    }
    VMenuItem {
        objectName: "textMenuSelectAll"
        text: "Select All"
        shortcutText: "\u2318A"
        enabled: root.editor.selectionEnd - root.editor.selectionStart < root.editor.length
        onTriggered: root.edit(() => root.editor.selectAll())
    }
}

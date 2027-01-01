import QtQuick
import Visualis.Ui

// The right-click menu of a text editor (#571), which is a TextEdit, TextArea, TextInput or TextField. Items declared
// in a TextMenu come after the items here. RightClick opens it for most fields, and a TextMenuTarget opens it for the
// rest.
VMenu {
    id: root

    required property var editor   // not an Item, whose type has none of the text properties
    // This says whether the menu has Undo and Redo, which act on the field's own text. It is false on the canvas and in
    // Reflow, because the menu bar's Undo there continues from the text to the song's history. The menu bar's Undo asks
    // a question when the slide is live, and these items wouldn't.
    property bool undoes: true
    minimumWidth: 170

    // A field can be destroyed while the menu still refers to it.
    readonly property bool hasSelection: (editor?.selectionStart ?? 0) !== (editor?.selectionEnd ?? 0)
    readonly property bool changeable: !(editor?.readOnly ?? true)
    // A password can't be copied.
    readonly property bool readable: (editor?.echoMode ?? TextInput.Normal) === TextInput.Normal

    // The menu has the focus while it is open. An editor saves what was typed when it loses the focus, so the editor
    // gets the focus back before the text changes.
    function edit(change: var) {
        root.editor.forceActiveFocus(Qt.PopupFocusReason)
        change()
    }

    // Prepares the editor for a right-click at a point in it. This works as in Mac text fields. A click in the selection
    // keeps the selection. A click elsewhere puts the caret there.
    function aimAt(at: point) {
        root.editor.forceActiveFocus(Qt.MouseFocusReason)
        const caret = root.editor.positionAt(at.x, at.y)
        // `caret` is the gap nearest to the click, which can be on either side of the clicked character. A TextInput can
        // tell which character was clicked, but a TextEdit can't. Only a TextEdit includes its padding in
        // positionToRectangle.
        const clicked = root.editor.echoMode !== undefined
            ? root.editor.positionAt(at.x, at.y, TextInput.CursorOnCharacter)
            : at.x < root.editor.positionToRectangle(caret).x ? caret - 1 : caret
        if (clicked < root.editor.selectionStart || clicked >= root.editor.selectionEnd)
            root.editor.cursorPosition = caret
    }

    VMenuItem {
        objectName: "textMenuUndo"
        text: "Undo"
        shortcutText: "\u2318Z"
        offered: root.undoes && root.changeable
        enabled: root.editor?.canUndo ?? false
        onTriggered: root.edit(() => root.editor.undo())
    }
    VMenuItem {
        objectName: "textMenuRedo"
        text: "Redo"
        shortcutText: "\u21E7\u2318Z"
        offered: root.undoes && root.changeable
        enabled: root.editor?.canRedo ?? false
        onTriggered: root.edit(() => root.editor.redo())
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "textMenuCut"
        text: "Cut"
        shortcutText: "\u2318X"
        offered: root.changeable
        enabled: root.hasSelection && root.readable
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
        offered: root.changeable
        enabled: root.editor?.canPaste ?? false
        onTriggered: root.edit(() => root.editor.paste())
    }
    VMenuItem {
        objectName: "textMenuDelete"
        text: "Delete"
        offered: root.changeable
        enabled: root.hasSelection
        onTriggered: root.edit(() => root.editor.remove(root.editor.selectionStart, root.editor.selectionEnd))
    }
    VMenuItem {
        objectName: "textMenuSelectAll"
        text: "Select All"
        shortcutText: "\u2318A"
        enabled: root.editor !== null && root.editor.selectionEnd - root.editor.selectionStart < root.editor.length
        onTriggered: root.edit(() => root.editor.selectAll())
    }
}

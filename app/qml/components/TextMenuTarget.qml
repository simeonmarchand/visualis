import QtQuick
import Visualis.Ui

// Gives a text editor its right-click menu (#571). Put it over the editor, or over the box that the editor is in. Qt
// gives TextArea and TextField their own menu. That menu stays closed, because this target takes the press.
MenuTarget {
    id: target

    required property var editor
    property TextMenu menu: TextMenu { editor: target.editor }

    menuFor: at => {
        target.editor.forceActiveFocus(Qt.MouseFocusReason)
        target.placeCaret(target.mapToItem(target.editor, at))
        return target.menu
    }

    // This works as in Mac text fields. A click in the selection keeps the selection. A click elsewhere puts the caret
    // there.
    function placeCaret(at: point) {
        const caret = target.editor.positionAt(at.x, at.y)
        // `caret` is the gap nearest to the click, which can be on either side of the clicked character. A TextInput can
        // tell which character was clicked, but a TextEdit can't. Only a TextEdit counts its padding in
        // positionToRectangle.
        const clicked = target.editor.echoMode !== undefined
            ? target.editor.positionAt(at.x, at.y, TextInput.CursorOnCharacter)
            : at.x < target.editor.positionToRectangle(caret).x ? caret - 1 : caret
        if (clicked < target.editor.selectionStart || clicked >= target.editor.selectionEnd)
            target.editor.cursorPosition = caret
    }
}

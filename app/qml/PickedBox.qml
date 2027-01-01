import QtQuick
import Visualis.Ui

// Theme mode's box that the Edit menu acts on (#642). Cut, Copy and Duplicate need a box that the user picked, by the
// Delete key's rule (#553). With none picked, Duplicate is for the template. Paste needs only a copied box.
EditTarget {
    id: picked

    required property ThemeView view
    readonly property var box: view.keysBox

    canCut: box?.removeRefusal === ""
    canCopy: box !== null
    canPaste: view.templateEditor.pasteRefusal === ""
    canDuplicate: box === null || box.duplicateRefusal === ""
    cutText: box ? "Cut Box" : "Cut"
    copyText: box ? "Copy Box" : "Copy"
    pasteText: "Paste Box"
    duplicateText: box ? "Duplicate Box" : "Duplicate Template"

    onCommandRequested: command => {
        if (command === "duplicate" && !picked.box)
            picked.view.duplicateTemplate()
        else
            picked.view.runOnBox(command)
    }
}

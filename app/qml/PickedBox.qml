import QtQuick
import Visualis.Ui

// The box that the Edit menu acts on in Theme mode (#642). Copy and Duplicate need a box that the user picked. Cut needs
// more, as the Delete key does (#553). If no box is picked, Duplicate copies the template. Paste needs only a copied box.
EditTarget {
    id: picked

    required property ThemeView view
    readonly property var box: view.pickedBox

    canCut: view.cutBox?.removeRefusal === ""
    canCopy: box !== null
    canPaste: view.templateEditor.pasteRefusal === ""
    canDuplicate: box === null || box.duplicateRefusal === ""
    cutText: box || view.cutBox ? "Cut Box" : "Cut"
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

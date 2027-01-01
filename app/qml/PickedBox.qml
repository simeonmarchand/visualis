import QtQuick
import Visualis.Ui

// The box that the Edit menu acts on in Theme mode (#642). ThemeView has the rule for when Copy and Duplicate act on a
// box, and the stricter one for Cut. Without a box, Duplicate copies the template. Paste needs only a copied box.
EditTarget {
    id: picked

    required property ThemeView view
    readonly property var box: view.pickedBox

    canCut: view.cutBox?.removeRefusal === ""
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

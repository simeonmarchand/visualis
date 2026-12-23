import QtQuick
import Visualis.Ui

// Makes an edit, and asks first if the edit would change what's on air (#580).
LiveQuestionDialog {
    id: dialog

    // Set by run().
    property string asked: ""
    property var changesAir: air => false
    property var edit: () => {}

    // `question` is the title. `changesAir` takes AirGuard.onAir and returns whether the edit changes it.
    function run(question: string, acceptText: string, changesAir: var, edit: var) {
        if (!changesAir(AirGuard.onAir)) {
            edit()
            return
        }
        dialog.asked = question
        dialog.acceptText = acceptText
        dialog.edit = edit
        dialog.changesAir = changesAir
        dialog.open()
    }

    question: changesAir(AirGuard.onAir) ? asked : ""
    details: "This changes the slide that's live now, \"" + AirGuard.onAir.name + "\". Undo brings it back."
    acceptVariant: "danger"
    onAccepted: edit()
}

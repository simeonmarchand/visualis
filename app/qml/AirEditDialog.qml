import QtQuick
import Visualis.Ui

// Asks before an edit that would change what's on air (#580), as deleting the live slide does.
ConfirmDialog {
    id: dialog

    // Set by run().
    property var changesAir: () => false
    property var edit: () => {}

    // Makes `edit`, and asks first if changesAir() is true. `question` is the title.
    function run(question: string, message: string, acceptText: string, changesAir: var, edit: var) {
        if (!changesAir()) {
            edit()
            return
        }
        dialog.title = question
        dialog.message = message
        dialog.acceptText = acceptText
        dialog.edit = edit
        dialog.changesAir = changesAir
        dialog.open()
    }

    duringService: true
    needed: AirQuestions.revision >= 0 && changesAir()
    acceptVariant: "danger"
    onAccepted: edit()
}

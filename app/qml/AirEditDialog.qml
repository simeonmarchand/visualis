import QtQuick
import Visualis.Ui

// Makes an edit, and asks first if the edit would change what's on air (#580).
LiveQuestionDialog {
    id: dialog

    // The end of the message, which says whether Undo can revert the edit.
    property string undoNote: "Undo brings it back."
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
    // A blank step has no words to quote. Only an edit to its order takes it off the screen (#595). The next slide
    // can also be a blank step, so this text doesn't say that lyrics come next.
    details: (AirGuard.onAir.blankStep
              ? "The live slide has no lyrics, and the new order leaves it out. Another slide will take its place on the screen. "
              : "This changes the slide that's live now, \"" + AirGuard.onAir.name + "\". ") + undoNote
    acceptVariant: "danger"
    onAccepted: edit()
}

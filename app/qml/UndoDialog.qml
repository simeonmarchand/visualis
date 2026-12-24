import QtQuick
import Visualis.Ui

// Runs Undo and Redo, and asks first if the step takes the live slide off the screen (#594). `editor` is the
// current mode's SongEditor, ReflowTyping or TemplateEditor. They share no type, so each one has the functions
// called here.
AirEditDialog {
    id: dialog

    // This leaves out `undoNote`, for the reason given in ArrangementDefaultDialog.
    details: "The live slide, \"" + AirGuard.onAir.name + "\", will leave the screen."

    // This reads canUndo and canRedo so that a history change while the question is open checks it again.
    function undo(editor: var) {
        editor.prepareUndo()
        dialog.run("Undo the last change?", "Undo",
                   air => editor.canUndo && editor.undoChangesAir(air),
                   () => editor.undo())
    }

    function redo(editor: var) {
        editor.prepareUndo()
        dialog.run("Redo the change?", "Redo",
                   air => editor.canRedo && editor.redoChangesAir(air),
                   () => editor.redo())
    }
}

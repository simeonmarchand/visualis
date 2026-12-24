import QtQuick
import Visualis.Ui

// Runs Undo and Redo, and asks first if the step takes the live slide off the screen (#594). `editor` is the current
// mode's SongEditor, ReflowTyping or TemplateEditor, which share no type. A TemplateEditor has no undoChangesAir,
// because a template's steps don't change which slides play.
AirEditDialog {
    id: dialog

    // This leaves out `undoNote`, for the reason that ArrangementDefaultDialog gives.
    details: "The live slide, \"" + AirGuard.onAir.name + "\", will leave the screen."

    // Reading canUndo and canRedo checks the question again when the history changes while it's open.
    function undo(editor: var) {
        dialog.run("Undo the last change?", "Undo",
                   air => editor.canUndo && (editor.undoChangesAir?.(air) ?? false),
                   () => editor.undo())
    }

    function redo(editor: var) {
        dialog.run("Redo the change?", "Redo",
                   air => editor.canRedo && (editor.redoChangesAir?.(air) ?? false),
                   () => editor.redo())
    }
}

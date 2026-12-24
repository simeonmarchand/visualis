import QtQuick
import Visualis.Ui

// Asks before another arrangement takes the live slide off the screen (#591). Show's Arrangements bar and Edit's
// Song tab use it. `editor` is the ArrangementEditor or SongEditor that makes the change, and `arrangement` is an
// entry of its `arrangements`.
AirEditDialog {
    id: dialog

    property string arrangementName: ""   // set by the functions below

    // This leaves out `undoNote`. In Show "This can't be undone" would mislead, because the operator can pick the
    // old arrangement again, and in Edit Undo restores the default but not the slide that was live.
    details: "The live slide, \"" + AirGuard.onAir.name + "\", isn't in \"" + arrangementName + "\". It will leave the screen."

    function makeDefault(editor: var, arrangement: var) {
        const songId = editor.songId
        dialog.arrangementName = arrangement.name
        dialog.run("Make \"" + arrangement.name + "\" the default?", "Make Default",
                   air => air.changingDefault(songId, arrangement.id, editor.arrangements),
                   () => {
                       if (editor.songId === songId)
                           editor.makeDefaultArrangement(arrangement.id)
                   })
    }

    // For one service item.
    function switchItem(editor: ArrangementEditor, arrangement: var) {
        const itemId = editor.itemId
        // For "Follow song default", the question names the default.
        const played = arrangement.followsDefault ? editor.arrangements.find(a => a.isDefault) : arrangement
        dialog.arrangementName = played.name
        dialog.run("Switch to \"" + dialog.arrangementName + "\"?", "Switch",
                   air => air.changingItemArrangement(itemId, arrangement.groupIds),
                   () => {
                       if (editor.itemId === itemId)
                           editor.selectArrangement(arrangement.id)
                   })
    }
}

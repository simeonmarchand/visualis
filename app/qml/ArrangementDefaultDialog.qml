import QtQuick
import Visualis.Ui

// Asks before another arrangement takes the live slide off the screen (#591). Show's Arrangements bar and Edit's
// Song tab use it. `editor` is the ArrangementEditor or SongEditor that makes the change. `arrangement` is an
// entry of its `arrangements`.
AirEditDialog {
    id: dialog

    property string arrangementName: ""   // set by the functions below

    // This leaves out `undoNote`, because "This can't be undone" would mislead. In Show, the operator can pick the
    // old arrangement again. In Edit, Undo restores the default but not the slide that was live.
    details: "The live slide, \"" + AirGuard.onAir.name + "\", isn't in \"" + arrangementName + "\". It will leave the screen."

    // The name of the arrangement that entry `id` plays now, or "" if the entry is gone. For "Follow song default",
    // this is the default's name.
    function playedName(arrangements: var, id: string): string {
        const entry = arrangements.find(a => a.id === id)
        return (entry?.followsDefault ? arrangements.find(a => a.isDefault) : entry)?.name ?? ""
    }

    // An edit can change the list while the question is open. The question closes if it no longer applies, or if
    // its words aren't true any more.
    function makeDefault(editor: var, arrangement: var) {
        const songId = editor.songId, name = playedName(editor.arrangements, arrangement.id)
        dialog.arrangementName = name
        dialog.run("Make \"" + name + "\" the default?", "Make Default",
                   air => playedName(editor.arrangements, arrangement.id) === name
                          && air.changingDefault(songId, arrangement.id, editor.arrangements),
                   () => {
                       if (editor.songId === songId)
                           editor.makeDefaultArrangement(arrangement.id)
                   })
    }

    // For one service item.
    function switchItem(editor: ArrangementEditor, arrangement: var) {
        const itemId = editor.itemId, name = playedName(editor.arrangements, arrangement.id)
        dialog.arrangementName = name
        dialog.run("Switch to \"" + name + "\"?", "Switch",
                   air => playedName(editor.arrangements, arrangement.id) === name
                          && air.changingItemArrangement(itemId, arrangement.id, editor.arrangements),
                   () => {
                       if (editor.itemId === itemId)
                           editor.selectArrangement(arrangement.id)
                   })
    }
}

import QtQuick
import Visualis.Ui

// Edit works on the saved song, so opening it asks what to do with the typing that Reflow holds for
// that song (#581).
ConfirmDialog {
    id: dialog

    property string songId: ""
    // Apply was chosen. Main opens the song in the session first, so that Apply is one of its undo steps.
    signal applying(string songId)
    // The typing was applied or discarded, so Edit can open the song.
    signal settled(string songId)

    title: "Apply your typing in Reflow?"
    acceptText: "Apply"
    alternateText: "Discard"

    // Opens the question if song `id` has typing held. Returns false if there's nothing to ask.
    function ask(id: string): bool {
        HeldTyping.settleWanted()
        if (!HeldTyping.holds(id))
            return false
        songId = id
        message = HeldTyping.messageFor(id) + " Edit shows the saved song, without your typing."
        open()
        return true
    }

    // Asks again if Apply couldn't save it, for example because the lyrics changed underneath.
    function finish() {
        if (!ask(songId))
            settled(songId)
    }

    onAccepted: {
        applying(songId)
        HeldTyping.apply(songId)
        Qt.callLater(finish)
    }
    onAlternate: {
        HeldTyping.discard(songId)
        Qt.callLater(finish)
    }

    // Nothing is left to ask, for example because the song stopped being live.
    Connections {
        target: HeldTyping
        enabled: dialog.visible
        function onChanged() {
            if (!HeldTyping.holds(dialog.songId))
                dialog.close()
        }
    }
}

import QtQuick
import Visualis.Ui

// Edit works on the saved song, so opening Edit asks what to do with the typing that Reflow holds for
// that song (#581).
ConfirmDialog {
    id: dialog

    property string songId: ""
    // The operator chose Apply. Main opens the song in the session first, so that Apply is an undo step there.
    signal applying(string songId)
    // The operator applied or discarded the typing, so Edit can open the song.
    signal settled(string songId)

    title: "Apply your typing in Reflow?"
    acceptText: "Apply"
    alternateText: "Discard"

    // Opens the dialog if song `id` has held typing. Returns false if there's nothing to ask.
    function ask(id: string): bool {
        HeldTyping.settleWanted()
        if (!HeldTyping.holds(id))
            return false
        songId = id
        message = HeldTyping.messageFor(id) + " Edit shows the saved song, without your typing."
        open()
        return true
    }

    // Asks again if Apply couldn't save the typing, for example because the lyrics changed after it began.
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

    // There is nothing left to ask, for example because the song stopped being live.
    Connections {
        target: HeldTyping
        enabled: dialog.visible
        function onChanged() {
            if (!HeldTyping.holds(dialog.songId))
                dialog.close()
        }
    }
}

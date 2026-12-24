import QtQuick
import Visualis.Ui

// Edit works on the saved song, so opening Edit asks what to do with the typing that Reflow holds for
// that song (#581).
ConfirmDialog {
    id: dialog

    property string songId: ""
    // What `message` says about the song (HeldTyping::changeFor). Apply replaces newer lyrics only if the
    // operator read about them here.
    property int seen: 0
    property bool answered: false
    // The operator chose Apply or Discard. Main opens the song in the session first, so that Undo can take
    // it back.
    signal opening(string songId)
    // The operator applied or discarded the typing, or it was saved meanwhile, so Edit can open the song.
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
        answered = false
        refresh()
        open()
        return true
    }

    function refresh() {
        seen = HeldTyping.changeFor(songId)
        message = HeldTyping.messageFor(songId) + " Edit shows the saved song, without your typing."
    }

    // Asks again if Apply couldn't save the typing, for example because the lyrics changed after it began.
    function finish() {
        if (!ask(songId))
            settled(songId)
    }

    onAccepted: {
        answered = true
        opening(songId)
        HeldTyping.apply(songId, seen)
        Qt.callLater(finish)
    }
    onAlternate: {
        answered = true
        opening(songId)
        HeldTyping.discard(songId)
        Qt.callLater(finish)
    }

    Connections {
        target: HeldTyping
        enabled: dialog.visible && !dialog.answered
        function onChanged() {
            if (HeldTyping.holds(dialog.songId)) {
                dialog.refresh()
                return
            }
            // There is nothing left to ask, for example because the song stopped being live.
            dialog.answered = true
            dialog.close()
            dialog.settled(dialog.songId)
        }
    }
}

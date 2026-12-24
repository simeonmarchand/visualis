import QtQuick
import Visualis.Ui

// Edit works on the saved song, so opening Edit asks what to do with the typing that Reflow holds for
// that song (#581).
LiveQuestionDialog {
    id: dialog

    property string songId: ""
    // What `details` says about the song (HeldTyping::changeFor). Apply replaces newer lyrics only if the
    // operator read about them here.
    property int seen: 0
    property bool asking: false
    // The operator chose Apply or Discard. Main opens the song in the session first, so that Undo can take
    // it back.
    signal opening(string songId)
    // The operator applied or discarded the typing, so Edit can open the song.
    signal settled(string songId)
    // The typing was saved while the question was open, for example because the song stopped being live.
    signal nothingLeft(string songId)

    question: asking ? "Apply your typing in Reflow?" : ""
    acceptText: "Apply"
    alternateText: "Discard"

    // Opens the dialog if song `id` has held typing. Returns false if there's nothing to ask.
    function ask(id: string): bool {
        HeldTyping.settleWanted()
        if (!HeldTyping.holds(id))
            return false
        songId = id
        asking = true
        refresh()
        open()
        return true
    }

    function refresh() {
        seen = HeldTyping.changeFor(songId)
        details = HeldTyping.messageFor(songId) + " Edit shows the saved song, without your typing."
    }

    // Asks again if Apply couldn't save the typing, for example because the lyrics changed after it began.
    function finish() {
        if (!ask(songId))
            settled(songId)
    }

    onAccepted: {
        asking = false
        opening(songId)
        HeldTyping.apply(songId, seen)
        Qt.callLater(finish)
    }
    onAlternate: {
        asking = false
        opening(songId)
        HeldTyping.discard(songId)
        Qt.callLater(finish)
    }

    Connections {
        target: HeldTyping
        enabled: dialog.visible && dialog.asking
        function onChanged() {
            if (HeldTyping.holds(dialog.songId)) {
                dialog.refresh()
                return
            }
            dialog.asking = false   // closes it
            dialog.nothingLeft(dialog.songId)
        }
    }
}

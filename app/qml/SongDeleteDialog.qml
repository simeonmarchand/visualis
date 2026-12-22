import Visualis.Ui

// Asks before a song is deleted from the library. Edit's Delete song… and the Delete key on the
// sidebar's song list (#557) use it.
DeleteConfirm {
    id: dialog

    property string songId: ""
    property string songTitle: ""

    function ask(id: string, title: string) {
        songId = id
        songTitle = title
        open()
    }

    title: "Delete \"" + dialog.songTitle + "\"?"
    message: "The song and its arrangements are removed from the library. What's on screen now stays."
}

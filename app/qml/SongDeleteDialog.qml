import Visualis.Ui

// Asks before deleting a song from the library. Used by Edit's Delete song… and by the Delete key
// on the sidebar's song list (#557).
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

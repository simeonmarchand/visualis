import QtQuick
import Visualis.Ui

// Always asks before deleting an arrangement (#580). Used by Show's Arrangements bar and by Edit's Song tab.
DeleteConfirm {
    id: dialog

    property string songId: ""
    property string arrangementId: ""
    // The end of the message, which says whether Undo can bring the arrangement back.
    property string undoNote: ""

    function ask(songId: string, arrangementId: string, name: string, isDefault: bool) {
        dialog.songId = songId
        dialog.arrangementId = arrangementId
        title = "Delete the arrangement \"" + name + "\"?"
        const users = ServiceList.arrangementUsedBy(songId, arrangementId, isDefault)
        const titles = users.filter((title, i) => users.indexOf(title) === i).map(title => "\"" + title + "\"").join(", ")
        const use = users.length === 1 ? titles + " uses it in the open service. "
                  : users.length > 1 ? users.length + " items in the open service use it: " + titles + ". " : ""
        message = use + undoNote
        open()
    }

    duringService: true
}

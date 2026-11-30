pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Edit mode (#154 stub). The song editor is still its own window for now; it lives here so
// that embedding it later doesn't touch Main.
Item {
    id: view
    objectName: "editView"

    required property SongEditor session

    property bool available: false
    // The editor window in front takes the keys, like a dialog.
    readonly property bool dialogOpen: editorWindow.visible && editorWindow.active

    function commitPending() {
        if (editorWindow.visible)
            editorWindow.commitPending()
    }

    function edit(songId: string) {
        editorWindow.edit(songId)
    }

    SongEditorWindow {
        id: editorWindow
        editor: view.session
    }
}

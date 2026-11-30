pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Theme mode (#154 stub). The template editor is still its own window for now; it lives here
// so that embedding it later doesn't touch Main.
Item {
    id: view
    objectName: "themeView"

    // The audience output's width / height.
    property real aspect: 16 / 9

    property bool available: false
    // The editor window in front takes the keys, like a dialog.
    readonly property bool dialogOpen: editorWindow.visible && editorWindow.active

    function commitPending() {
        if (editorWindow.visible)
            editorWindow.commitPending()
    }

    function open() {
        editorWindow.open()
    }

    TemplateEditorWindow {
        id: editorWindow
        aspect: view.aspect
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// What the Edit and Reflow modes share (#158): Main's song session, the design system's colors
// for the controls inside, and the empty state. Picking a song in the sidebar opens it here;
// typing not yet applied is saved first (each view's onLeavingDocument).
Pane {
    id: view

    required property SongEditor session

    // The view contract (#154); each view adds `dialogOpen` and `commitPending()`.
    property bool available: true
    property string emptyPrompt: "Pick a song in the sidebar"
    // Whether the view has its document; a view that also edits a reading (#206) says which.
    property bool documentLoaded: session.loaded

    // What went wrong with the song, for the view to show.
    readonly property string problems: [session.error].concat(session.warnings).filter(s => s !== "").join("\n")

    // While the mode shows, it edits the sidebar's pick; Main's editSong picks the song it opens.
    readonly property string pickedId: SongLibrary.selectedId
    onPickedIdChanged: if (visible) openPicked()
    onVisibleChanged: if (visible) openPicked()

    function openPicked() {
        if (pickedId !== "" && pickedId !== session.songId)
            session.songId = pickedId
    }

    padding: Theme.lg
    background: Rectangle { color: Theme.bgPanel }
    palette {
        window: Theme.bgPanel
        windowText: Theme.textPrimary
        base: Theme.bgSurface
        alternateBase: Theme.bgElevated
        text: Theme.textPrimary
        placeholderText: Theme.textTertiary
        button: Theme.bgSurface
        buttonText: Theme.textPrimary
        brightText: Theme.textPrimary
        highlight: Theme.accent
        highlightedText: Theme.textOnAccent
        light: Theme.bgSurfaceHover
        midlight: Theme.bgSurfaceHover
        mid: Theme.borderDefault
        dark: Theme.bgSurfacePressed
        shadow: Theme.canvasBlack
        toolTipBase: Theme.bgElevated
        toolTipText: Theme.textPrimary
    }

    Label {
        objectName: "pickASong"
        anchors.centerIn: parent
        visible: !view.documentLoaded
        text: view.emptyPrompt
        font: Theme.fontBody
        color: Theme.textSecondary
    }
}

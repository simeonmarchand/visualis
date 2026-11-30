pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// What the Edit and Reflow modes share (#158): Main's song session, the design system's colors
// for the controls inside, and the empty state. Picking a song in the sidebar opens it here;
// typing not yet applied is saved first (each view's onLeavingSong).
Pane {
    id: view

    required property SongEditor session

    // The view contract (#154); each view adds `dialogOpen` and `commitPending()`.
    property bool available: true

    // What went wrong with the song, for the view to show.
    readonly property string problems: [session.error].concat(session.warnings).filter(s => s !== "").join("\n")

    // The sidebar's pick opens at once while the mode shows. One made in another mode opens when
    // this one shows, unless a song was opened by name since (an item's Edit…).
    readonly property string pickedId: SongLibrary.selectedId
    readonly property string openId: session.songId
    property bool pickWaiting: false
    onPickedIdChanged: {
        pickWaiting = true
        if (visible)
            openPicked()
    }
    onOpenIdChanged: pickWaiting = false
    onVisibleChanged: if (visible && (pickWaiting || !session.loaded)) openPicked()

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
        visible: !view.session.loaded
        text: "Pick a song in the sidebar"
        font: Theme.fontBody
        color: Theme.textSecondary
    }
}

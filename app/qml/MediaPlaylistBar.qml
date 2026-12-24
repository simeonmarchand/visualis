pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The button above the media grid (#419). Its label is the name of what the grid shows, either All
// Media or the open playlist. Its menu switches between them, and creates, renames and deletes playlists.
// It also sets how long the open playlist's stills stay up (#574).
Button {
    id: bar
    objectName: "mediaPlaylistButton"

    property string playlistId: ""   // the open playlist; "" for All Media
    readonly property string playlistName: MediaPlaylists.entries.find(e => e.id === playlistId)?.name ?? ""

    property bool hasStills: false   // the open playlist has an image; set by the pane
    signal stillLengthRequested()

    // Asks for a name and creates a playlist with these files. When there are no files, it opens the new
    // playlist so the operator can add some.
    function askNew(assets: var) {
        newDialog.assets = assets
        newDialog.open()
    }

    // The reason the last edit failed. A dialog shows it instead of the pane.
    function takeReport(): string {
        const why = MediaPlaylists.report
        MediaPlaylists.clearReport()
        return why
    }

    implicitHeight: 28
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    leftPadding: Theme.sm + 2
    rightPadding: Theme.sm
    topPadding: 0
    bottomPadding: 0
    text: playlistId === "" ? "All Media" : playlistName
    onClicked: menu.popup(bar, 0, bar.height + 2)

    contentItem: RowLayout {
        spacing: Theme.xs

        Text {
            Layout.fillWidth: true
            text: bar.text
            font: Theme.fontBodyMedium
            color: Theme.textPrimary
            elide: Text.ElideRight
        }
        VIcon {
            name: "chevron-down"
            size: 14
            color: Theme.textSecondary
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: bar.down ? Theme.bgSurfacePressed : bar.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
        border.width: 1
        border.color: bar.hovered ? Theme.borderStrong : Theme.borderDefault
    }

    Connections {
        target: MediaPlaylists
        function onListChanged() {
            if (!MediaPlaylists.entries.some(e => e.id === bar.playlistId))
                bar.playlistId = ""
        }
    }
    // An export can put the same playlist in another library, so the list alone doesn't show the change.
    Connections {
        target: SongLibrary
        function onLibraryChanged() { bar.playlistId = "" }
    }

    ChoiceMenu {
        id: menu
        objectName: "mediaPlaylistMenu"
        minimumWidth: 200
        chosen: bar.playlistId
        noneText: "All Media"
        noneObjectName: "mediaPlaylistAll"
        entryObjectNamePrefix: "mediaPlaylist_"
        entries: MediaPlaylists.entries
        onPicked: entry => bar.playlistId = entry.id

        VMenuSeparator {
            visible: MediaPlaylists.entries.length > 0   // else it would follow the one below All Media
            height: visible ? implicitHeight : 0
        }
        VMenuItem {
            objectName: "newMediaPlaylist"
            text: "New Playlist…"
            inChoiceList: true
            onTriggered: bar.askNew([])
        }
        // The items below are also disabled while they're hidden, so the arrow keys pass over them.
        VMenuItem {
            objectName: "renameMediaPlaylist"
            text: "Rename Playlist…"
            inChoiceList: true
            visible: bar.playlistId !== ""
            enabled: bar.playlistId !== ""
            height: visible ? implicitHeight : 0
            onTriggered: {
                renameDialog.playlistId = bar.playlistId
                renameDialog.initialName = bar.playlistName
                renameDialog.open()
            }
        }
        VMenuItem {
            objectName: "playlistStillLength"
            text: "How Long Stills Stay Up…"
            inChoiceList: true
            readonly property bool offered: bar.playlistId !== "" && bar.hasStills
            visible: offered
            enabled: offered
            height: visible ? implicitHeight : 0
            onTriggered: bar.stillLengthRequested()
        }
        VMenuItem {
            objectName: "deleteMediaPlaylist"
            text: "Delete Playlist…"
            inChoiceList: true
            visible: bar.playlistId !== ""
            enabled: bar.playlistId !== ""
            height: visible ? implicitHeight : 0
            onTriggered: {
                deleteDialog.playlistId = bar.playlistId
                deleteDialog.playlistName = bar.playlistName
                deleteDialog.open()
            }
        }
    }

    NameDialog {
        id: newDialog
        objectName: "newMediaPlaylistDialog"
        property var assets: []
        title: "New playlist"
        placeholder: "Playlist, e.g. Announcements"
        onChosen: name => {
            const id = MediaPlaylists.add(name, assets)
            if (id === "")
                problem = bar.takeReport()
            else if (assets.length === 0)
                bar.playlistId = id
        }
    }

    NameDialog {
        id: renameDialog
        objectName: "renameMediaPlaylistDialog"
        property string playlistId: ""
        title: "Rename playlist"
        placeholder: "Playlist, e.g. Announcements"
        onChosen: name => {
            if (!MediaPlaylists.rename(playlistId, name))
                problem = bar.takeReport()
        }
    }

    DeleteConfirm {
        id: deleteDialog
        objectName: "mediaPlaylistDeleteDialog"
        property string playlistId: ""
        property string playlistName: ""
        title: "Delete \"" + playlistName + "\"?"
        message: "Its files stay in the library."
        onAccepted: MediaPlaylists.remove(playlistId)
    }
}

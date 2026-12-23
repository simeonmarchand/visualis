pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The submenu of the media tile menu that adds the file to a playlist (#419). It lists the playlists
// that don't have the file yet, then New Playlist….
VMenu {
    id: playlistsMenu
    title: "Add to Playlist"
    minimumWidth: 180

    property string assetId: ""
    // listFor() reads this once. A binding would rebuild the items when the click adds the file, and the
    // menu would stay open.
    property var entries: []

    signal newPlaylistRequested()

    function listFor(asset: string) {
        assetId = asset
        entries = MediaPlaylists.entriesWithout(asset)
    }

    Instantiator {
        model: playlistsMenu.entries
        delegate: VMenuItem {
            required property var modelData
            objectName: "addToPlaylist_" + modelData.id
            text: modelData.name
            onTriggered: MediaPlaylists.addMedia(modelData.id, [playlistsMenu.assetId])
        }
        onObjectAdded: (index, object) => playlistsMenu.insertItem(index, object)
        onObjectRemoved: (index, object) => playlistsMenu.removeItem(object)
    }
    VMenuSeparator {
        visible: playlistsMenu.entries.length > 0
        height: visible ? implicitHeight : 0
    }
    VMenuItem {
        objectName: "addToNewPlaylist"
        text: "New Playlist…"
        onTriggered: playlistsMenu.newPlaylistRequested()
    }
}

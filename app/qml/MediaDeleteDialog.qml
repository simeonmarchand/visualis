pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Always asks: deleting removes the file from the library. When something uses the asset, such as
// a service, a song, or a key or MIDI cue that sets it as the background, it says so, since nothing
// will show in its place. When it couldn't check, it says that. It also names the playlists the
// file is in (#419), without a warning.
DeleteConfirm {
    id: deleteDialog
    objectName: "mediaDeleteDialog"

    property string assetId: ""
    property string assetName: ""
    property var users: []           // what uses the asset, as far as it could check
    property bool unchecked: false   // the library, the mappings or the playlists couldn't be read
    property list<string> playlists: []

    function ask(id: string, name: string) {
        assetId = id
        assetName = name
        const used = MediaLibrary.usedBy(assetId)
        const mapped = InputMappings.runs("set_background", assetId)
        unchecked = used === undefined || mapped === undefined || MediaPlaylists.readError !== ""
        users = (used ?? []).concat(mapped ? ["a key or a MIDI cue"] : [])
        playlists = MediaPlaylists.namesWith(assetId)
        open()
    }

    title: "Delete \"" + assetName + "\"?"

    onAccepted: MediaLibrary.removeAsset(assetId)

    contentItem: ColumnLayout {
        spacing: Theme.sm

        UsageCallout {
            objectName: "mediaDeleteText"
            Layout.fillWidth: true
            users: deleteDialog.users
            unchecked: deleteDialog.unchecked
            unusedText: "It's removed from the library."
        }
        Label {
            objectName: "mediaDeletePlaylists"
            Layout.fillWidth: true
            visible: deleteDialog.playlists.length > 0
            text: "It's also taken off the " + (deleteDialog.playlists.length === 1 ? "playlist " : "playlists ")
                  + deleteDialog.playlists.map(name => "\u201c" + name + "\u201d").join(", ") + "."
            wrapMode: Text.WordWrap
            font: Theme.fontBody
            color: Theme.textSecondary
        }
    }
}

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
    property var users: []   // undefined when it couldn't check and found nothing that uses the asset
    property bool mappingsUnread: false   // `users` then leaves out any key or MIDI cue (#610)
    property list<string> playlists: []

    function ask(id: string, name: string) {
        assetId = id
        assetName = name
        const used = MediaLibrary.usedBy(assetId)
        const mapped = InputMappings.runs("set_background", assetId)
        mappingsUnread = mapped === undefined
        if (used === undefined || (mappingsUnread && used.length === 0))
            users = undefined
        else
            users = mapped ? used.concat("a key or a MIDI cue") : used
        playlists = MediaPlaylists.namesWith(assetId)
        open()
    }

    title: "Delete \"" + assetName + "\"?"

    onAccepted: MediaLibrary.removeAsset(assetId)

    contentItem: ColumnLayout {
        spacing: Theme.sm

        VCallout {
            objectName: "mediaDeleteText"
            Layout.fillWidth: true
            tone: deleteDialog.users?.length === 0 ? "neutral" : "danger"
            icon: deleteDialog.users?.length === 0 ? "" : "alert-triangle"
            text: deleteDialog.users === undefined
                  ? "Visualis couldn't check what uses it. If something does, nothing will show in its place."
                  : deleteDialog.users.length === 0
                  ? "It's removed from the library."
                  : "It's used by " + deleteDialog.users.join(", ") + ". Nothing will show in its place."
                    + (deleteDialog.mappingsUnread ? " Visualis couldn't check the keys and MIDI cues." : "")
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

pragma ComponentBehavior: Bound

import QtQuick
import Visualis.Ui

// Always asks: deleting removes the file from the library. When a service or song uses the
// asset (as a media item, a background, or a default), it says which, since nothing will
// show in its place.
DeleteConfirm {
    id: deleteDialog
    objectName: "mediaDeleteDialog"

    property string assetId: ""
    property string assetName: ""
    property var users: []

    function ask(id: string, name: string) {
        assetId = id
        assetName = name
        users = MediaLibrary.usedBy(assetId)
        open()
    }

    title: "Delete \"" + assetName + "\"?"

    onAccepted: MediaLibrary.removeAsset(assetId)

    contentItem: VCallout {
        objectName: "mediaDeleteText"
        tone: deleteDialog.users.length > 0 ? "danger" : "neutral"
        icon: deleteDialog.users.length > 0 ? "alert-triangle" : ""
        text: deleteDialog.users.length === 0
              ? "It's removed from the library."
              : "It's used by " + deleteDialog.users.join(", ") + ". Nothing will show in its place."
    }
}

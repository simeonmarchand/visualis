pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Always asks: deleting removes the file from the library. When a service or song uses the
// asset (as a media item, a background, or a default), it says which, since nothing will
// show in its place.
VDialog {
    id: deleteDialog
    objectName: "mediaDeleteDialog"

    property string assetId: ""
    property string assetName: ""
    property var users: []

    function ask() {
        users = MediaLibrary.usedBy(assetId)
        open()
    }

    title: "Delete \"" + assetName + "\"?"
    iconName: "trash"
    iconColor: Theme.danger
    titleElide: Text.ElideMiddle

    onAccepted: MediaLibrary.removeAsset(assetId)

    contentItem: Rectangle {
        radius: Theme.radiusMd
        color: deleteDialog.users.length > 0 ? Theme.dangerMuted : Theme.bgPanel
        border.width: 1
        border.color: deleteDialog.users.length > 0 ? Theme.dangerBorder : Theme.borderSubtle
        implicitHeight: warningRow.implicitHeight + Theme.md * 2

        ScrollView {
            id: deleteScroll
            anchors.fill: parent
            anchors.margins: Theme.md
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: VScrollBar {}

            RowLayout {
                id: warningRow
                width: deleteScroll.availableWidth
                spacing: Theme.sm + 2

                VIcon {
                    visible: deleteDialog.users.length > 0
                    name: "alert-triangle"
                    size: 16
                    color: Theme.danger
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 1
                }

                Label {
                    objectName: "mediaDeleteText"
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: deleteDialog.users.length > 0 ? Theme.textPrimary : Theme.textSecondary
                    text: deleteDialog.users.length === 0
                          ? "It's removed from the library."
                          : "It's used by " + deleteDialog.users.join(", ")
                            + ". Nothing will show in its place."
                }
            }
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            onClicked: deleteDialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            text: "Delete"
            iconName: "trash"
            variant: "danger"
            onClicked: deleteDialog.accept()
        }
    }
}

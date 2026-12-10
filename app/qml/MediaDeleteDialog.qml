pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Always asks: deleting removes the file from the library. When a service or song uses the
// asset (as a media item, a background, or a default), it says which, since nothing will
// show in its place.
Dialog {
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
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(440, parent.width - 48) : 440
    height: parent ? Math.min(implicitHeight, Math.max(200, parent.height - 48)) : implicitHeight
    padding: 20

    onAccepted: MediaLibrary.removeAsset(assetId)

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                leftMargin: Theme.radiusLg
                rightMargin: Theme.radiusLg
                topMargin: 1
            }
            height: 1
            color: Theme.innerHighlight
        }
    }

    header: Item {
        implicitHeight: headerRow.implicitHeight + Theme.lg * 2

        RowLayout {
            id: headerRow
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 20
                rightMargin: 16
            }
            spacing: Theme.sm + 2

            VIcon {
                name: "trash"
                size: 18
                color: Theme.danger
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                text: deleteDialog.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                elide: Text.ElideMiddle
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            VIconButton {
                iconName: "x"
                iconSize: 15
                tooltipText: "Close"
                shortcutText: "Esc"
                Layout.alignment: Qt.AlignVCenter
                onClicked: deleteDialog.reject()
            }
        }

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                leftMargin: 1
                rightMargin: 1
            }
            height: 1
            color: Theme.borderSubtle
        }
    }

    contentItem: Rectangle {
        radius: Theme.radiusMd
        color: deleteDialog.users.length > 0 ? Theme.dangerMuted : Theme.bgSurface
        border.width: 1
        border.color: deleteDialog.users.length > 0
                      ? Qt.rgba(Theme.danger.r, Theme.danger.g, Theme.danger.b, 0.4)
                      : Theme.borderSubtle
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

    footer: Item {
        implicitHeight: footerRow.implicitHeight + Theme.lg * 2

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                leftMargin: 1
                rightMargin: 1
            }
            height: 1
            color: Theme.borderSubtle
        }

        RowLayout {
            id: footerRow
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 20
                rightMargin: 20
            }
            spacing: Theme.sm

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
}

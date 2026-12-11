pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The app's modal dialog: centred over the window on a scrim, with the elevated background and a
// header of an optional icon, the title and a close button (no header when `title` is empty).
// While it's open it counts in OpenDialogs, so the keys leave the output alone (#280). Put the
// buttons in a VDialogFooter.
Dialog {
    id: dialog

    property string iconName: ""
    property color iconColor: Theme.accent
    property int titleElide: Text.ElideRight
    // Narrower when the window is.
    property real preferredWidth: 440
    // The height is the content's, kept inside the window down to this.
    property real minimumHeight: 200

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(preferredWidth, parent.width - 48) : preferredWidth
    height: parent ? Math.min(implicitHeight, Math.max(minimumHeight, parent.height - 48)) : implicitHeight
    padding: 20

    onVisibleChanged: OpenDialogs.track(dialog, visible)
    Component.onDestruction: OpenDialogs.track(dialog, false)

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
        visible: dialog.title !== ""
        implicitHeight: visible ? headerRow.implicitHeight + Theme.lg * 2 : 0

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
                visible: dialog.iconName !== ""
                name: dialog.iconName
                size: 18
                color: dialog.iconColor
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                text: dialog.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                elide: dialog.titleElide
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            VIconButton {
                iconName: "x"
                iconSize: 15
                tooltipText: "Close"
                shortcutText: "Esc"
                Layout.alignment: Qt.AlignVCenter
                onClicked: dialog.reject()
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
}

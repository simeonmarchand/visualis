pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The app's modal dialog. It's centred over the window on a scrim and has the elevated background.
// Its header has an optional icon, the title and a close button. It has no header when `title` is
// empty. While it's open it counts in OpenDialogs, so Main ignores the output keys (#280). Put the
// buttons in a VDialogFooter.
Dialog {
    id: dialog

    property string iconName: ""
    property color iconColor: Theme.accent
    // Narrower when the window is narrow.
    property real preferredWidth: 440
    // The height is implicitHeight if set, else the content's height, and stays inside the window.
    // This value isn't a minimum height. It sets how far a short window may shrink the dialog
    // before the content overflows.
    property real squeezedHeight: 200

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(preferredWidth, parent.width - 48) : preferredWidth
    height: parent ? Math.min(implicitHeight, Math.max(squeezedHeight, parent.height - 48)) : implicitHeight
    padding: 20

    CountsAsOpen { open: dialog.visible }

    // #464: the dialog closes at once, so the second click of a double-click on a button that
    // closes it, or on the scrim, lands on whatever was under it, such as a slide tile that goes
    // live. The guard notes each press while the dialog is open, without taking it. When the
    // dialog closes, it takes a press that Qt would count as the second click of a double-click
    // with the last one: within the double-click distance and interval. It takes no keys, and the
    // dialog leaves OpenDialogs as it closes, so the output keys work at once.
    readonly property Item _clickGuard: Item {
        id: guard

        property point pressedAt
        property double pressedTime: 0   // ms since the epoch

        // In the window's content item, over the overlay rather than in it: the overlay takes
        // every click while it has a child, and its other children don't see a press on the scrim.
        parent: dialog.parent ? dialog.parent.parent : null
        anchors.fill: parent
        z: 1e9   // over the overlay, so also over any dialog still open under this one

        PointHandler {
            enabled: dialog.visible
            onActiveChanged: {
                if (active) {
                    guard.pressedAt = point.position
                    guard.pressedTime = Date.now()
                }
            }
        }

        MouseArea {
            readonly property real reach: Application.styleHints.mouseDoubleClickDistance
            visible: swallowing.running
            x: guard.pressedAt.x - reach
            y: guard.pressedAt.y - reach
            width: 2 * reach
            height: 2 * reach
        }

        Timer { id: swallowing }
    }

    onClosed: {
        const left = guard.pressedTime + Application.styleHints.mouseDoubleClickInterval - Date.now()
        if (left > 0) {
            swallowing.interval = left
            swallowing.restart()
        }
    }
    onAboutToShow: {
        swallowing.stop()
        guard.pressedTime = 0
    }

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
                objectName: "dialogTitle"
                text: dialog.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                // Elision keeps the end visible, such as the ? in Delete "…"? or the translation
                // in Paste … (BSB).
                elide: Text.ElideMiddle
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            VIconButton {
                objectName: "dialogClose"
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

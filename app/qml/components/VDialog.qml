pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The app's modal dialog. It's centred over the window on a scrim and has the elevated background.
// Its header has an optional icon, the title and a close button. It has no header when `title` is
// empty. While it's open it counts in OpenDialogs, so Main ignores the output keys (#280). A
// double-click that closes it has no effect on what's underneath (#464). Put the buttons in a
// VDialogFooter. In a side window, such as Settings, it's cancelled when the operator goes back to
// the operator window or closes the side window (#614).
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
    // False hides the header's close button, for a dialog that ends only through its own buttons.
    property bool closable: true
    // For a question that can come up during a service (#580). The live keys keep working while it's open.
    property bool duringService: false

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(preferredWidth, parent.width - 48) : preferredWidth
    height: parent ? Math.min(implicitHeight, Math.max(squeezedHeight, parent.height - 48)) : implicitHeight
    padding: 20

    CountsAsOpen {
        open: dialog.visible
        liveQuestion: dialog.duringService ? dialog : null
    }
    SecondClickGuard { popup: dialog }

    // Left open in a side window, the dialog would stop the live keys, and nothing in the operator
    // window would say why. It's rejected, not only closed, so that onRejected runs.
    readonly property SideWindow sideWindow: parent?.Window.window as SideWindow
    function cancelInSideWindow() {
        if (sideWindow && visible)
            reject()
    }
    Connections {
        target: OpenDialogs
        function onCancelUnattended() { dialog.cancelInSideWindow() }
    }
    Connections {
        target: dialog.sideWindow
        function onVisibleChanged() {
            if (!dialog.sideWindow.visible)
                dialog.cancelInSideWindow()
        }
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
                visible: dialog.closable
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

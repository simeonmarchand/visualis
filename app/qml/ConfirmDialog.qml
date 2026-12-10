pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A short question with Cancel and one action: a title, a line of text, and the action's
// button. Callers act in onAccepted.
Dialog {
    id: dialog

    property string message: ""
    property string acceptText: "OK"
    property string acceptVariant: "primary"

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    padding: Theme.lg
    implicitWidth: 340

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }

    header: Item {
        implicitHeight: titleLabel.implicitHeight + Theme.lg + Theme.xs
        Label {
            id: titleLabel
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: Theme.lg
            anchors.rightMargin: Theme.lg
            anchors.topMargin: Theme.lg
            text: dialog.title
            font: Theme.fontTitle
            color: Theme.textPrimary
            wrapMode: Text.WordWrap
        }
    }

    contentItem: Label {
        text: dialog.message
        font: Theme.fontBody
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }

    footer: Item {
        implicitHeight: actions.implicitHeight + Theme.lg
        RowLayout {
            id: actions
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: Theme.lg
            anchors.rightMargin: Theme.lg
            anchors.bottomMargin: Theme.lg
            spacing: Theme.sm

            Item { Layout.fillWidth: true }
            VButton {
                text: "Cancel"
                variant: "ghost"
                onClicked: dialog.reject()
            }
            VButton {
                text: dialog.acceptText
                variant: dialog.acceptVariant
                onClicked: dialog.accept()
            }
        }
    }
}

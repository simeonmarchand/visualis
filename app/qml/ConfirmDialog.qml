pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A short question with Cancel and one action: a title, a line of text, and the action's
// button. Callers act in onAccepted.
VDialog {
    id: dialog

    property string message: ""
    property string acceptText: "OK"
    property string acceptVariant: "primary"
    property string acceptIcon: ""
    // A second action, such as Discard. It gets a button when it has a text, and callers act in onAlternate.
    property string alternateText: ""
    signal alternate()

    contentItem: Label {
        text: dialog.message
        font: Theme.fontBody
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            onClicked: dialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "dialogAlternate"
            visible: dialog.alternateText !== ""
            text: dialog.alternateText
            variant: "secondary"
            onClicked: {
                dialog.close()
                dialog.alternate()
            }
        }

        VButton {
            objectName: "dialogAccept"
            text: dialog.acceptText
            iconName: dialog.acceptIcon
            variant: dialog.acceptVariant
            onClicked: dialog.accept()
        }
    }
}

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
    // A second action, such as Discard. Its button shows when it has a text. Callers act in onAlternate.
    property string alternateText: ""
    signal alternate()

    // Whether there is still something to ask. When this turns false, the dialog closes and does nothing.
    property bool needed: true

    // During a service, Cancel is the default, so Return and Esc both cancel.
    focus: duringService   // out of a text field, where the live keys would type
    returnCancels: duringService
    onNeededChanged: {
        if (!needed && visible)
            close()
    }

    contentItem: Label {
        objectName: "dialogMessage"
        text: dialog.message
        font: Theme.fontBody
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }

    footer: VDialogFooter {
        // Main handles these keys when an output's window has the focus.
        Shortcut {
            sequences: ["Return", "Enter"]
            enabled: dialog.visible && dialog.returnCancels
            autoRepeat: false
            onActivated: dialog.reject()
        }

        VButton {
            objectName: "dialogCancel"
            text: "Cancel"
            variant: dialog.duringService ? "primary" : "secondary"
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

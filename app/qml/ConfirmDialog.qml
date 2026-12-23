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

    // For a question that can come up during a service (#580). The live keys keep working while it's open.
    // Cancel is the default, so Return and Esc both cancel.
    property bool duringService: false
    // Whether there is still something to ask. When this turns false, the question closes and does nothing.
    property bool needed: true

    liveKeysGoOn: duringService
    focus: duringService   // out of a text field, where the live keys would type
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
            enabled: dialog.visible && dialog.duringService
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
            objectName: "dialogAccept"
            text: dialog.acceptText
            iconName: dialog.acceptIcon
            variant: dialog.acceptVariant
            onClicked: dialog.accept()
        }
    }
}

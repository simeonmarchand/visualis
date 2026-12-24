import QtQuick
import Visualis.Ui

// Asks before something live is removed (#580). Its text follows what's live. When `question` turns "",
// there's nothing left to ask, so the dialog closes and does nothing.
ConfirmDialog {
    id: dialog

    property string question: ""
    property string details: ""

    duringService: true
    needed: question !== ""
    iconName: "alert-triangle"
    iconColor: Theme.warning
    acceptVariant: "secondary"

    // The last question stays visible while the dialog closes.
    Binding on title {
        when: dialog.needed
        value: dialog.question
        restoreMode: Binding.RestoreNone
    }
    Binding on message {
        when: dialog.needed
        value: dialog.details
        restoreMode: Binding.RestoreNone
    }
}

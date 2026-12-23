import QtQuick
import Visualis.Ui

// Asks before quitting while an output shows something live (#580). AirQuestions decides when to ask.
ConfirmDialog {
    id: dialog

    duringService: true
    needed: AirQuestions.quitTitle !== ""
    iconName: "alert-triangle"
    iconColor: Theme.warning
    acceptText: "Quit"
    acceptVariant: "secondary"

    // The last question stays while the dialog closes.
    Binding on title {
        when: dialog.needed
        value: AirQuestions.quitTitle
        restoreMode: Binding.RestoreNone
    }
    Binding on message {
        when: dialog.needed
        value: AirQuestions.quitMessage
        restoreMode: Binding.RestoreNone
    }
}

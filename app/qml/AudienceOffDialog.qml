import QtQuick
import Visualis.Ui

// Turns an output off or on, for the toolbar, the keys and the Displays page. It asks before turning the
// audience output off while the audience sees something live (#580).
ConfirmDialog {
    id: dialog

    function toggle(role: string) {
        if (role === "audience" && AirQuestions.audienceOffTitle !== "")
            dialog.open()
        else
            OutputController.toggle(role)
    }

    duringService: true
    needed: AirQuestions.audienceOffTitle !== ""
    iconName: "alert-triangle"
    iconColor: Theme.warning
    acceptText: "Turn Off"
    acceptVariant: "secondary"
    onAccepted: OutputController.toggle("audience")

    // The last question stays while the dialog closes.
    Binding on title {
        when: dialog.needed
        value: AirQuestions.audienceOffTitle
        restoreMode: Binding.RestoreNone
    }
    Binding on message {
        when: dialog.needed
        value: AirQuestions.audienceOffMessage
        restoreMode: Binding.RestoreNone
    }
}

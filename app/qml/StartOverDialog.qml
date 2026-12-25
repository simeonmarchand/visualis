import QtQuick
import Visualis.Ui

// Asks before a damaged list in Settings is replaced with the built-in list (#612). Cancel is the default.
// The live keys work while the dialog is open, because nothing live changes. Only Esc and Return don't, so the
// dialog closes when the operator goes back to the operator window. Callers start over in onAccepted.
ConfirmDialog {
    id: dialog
    objectName: "startOverDialog"

    // Says what is replaced, and with what. The dialog shows it after "This replaces".
    required property string replacement

    title: "Start over?"
    message: "This replaces " + replacement + ". The damaged copy is kept in the library.\n\n"
             + "If you have a good earlier backup, restore it instead (Settings > Backup). Only a backup brings yours back."
    acceptText: "Start Over"
    acceptVariant: "danger"
    duringService: true

    Connections {
        target: OpenDialogs
        function onCancelUnattended() { dialog.close() }
    }
}

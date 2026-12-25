import QtQuick
import Visualis.Ui

// Asks before a damaged list in Settings is replaced with the built-in one (#612). Cancel is the default.
// The live keys work while it's open, because nothing live changes. Callers start over in onAccepted.
ConfirmDialog {
    objectName: "startOverDialog"

    // What is replaced, and with what. It follows "This replaces".
    required property string replacement

    title: "Start over?"
    message: "This replaces " + replacement + ". The damaged copy is kept in the library.\n\n"
             + "If you have a good earlier backup, restore it instead (Settings > Backup). Only a backup brings yours back."
    acceptText: "Start Over"
    acceptVariant: "danger"
    duringService: true
}

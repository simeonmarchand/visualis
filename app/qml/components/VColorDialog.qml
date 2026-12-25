import QtQuick
import QtQuick.Dialogs
import Visualis.Ui

// The app's colour picker. It's a ColorDialog that counts in OpenDialogs while it's open, so
// Main ignores the output keys (#280). OpenDialogs.cancelUnattended(null) cancels it (#442).
ColorDialog {
    id: dialog

    CountsAsOpen { open: dialog.visible }

    // Later, not now: OK in the native panel closes the panel before it accepts, and the closing
    // panel can give the focus back to the main window, which cancels the pickers. OK must win.
    function cancelIfOpen() {
        if (dialog.visible)
            dialog.reject()
    }

    Connections {
        target: OpenDialogs
        function onCancelUnattended(closedWindow) {
            if (closedWindow === null)   // closing Settings gives no reason to drop a picker elsewhere
                Qt.callLater(dialog.cancelIfOpen)
        }
    }
}

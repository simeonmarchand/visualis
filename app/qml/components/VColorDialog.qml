import QtQuick
import QtQuick.Dialogs
import Visualis.Ui

// The app's colour picker. It's a ColorDialog that counts in OpenDialogs while it's open, so
// Main ignores the output keys (#280). OpenDialogs.cancelColorPickers() closes it as Cancel
// would (#442).
ColorDialog {
    id: dialog

    CountsAsOpen { open: dialog.visible }

    Connections {
        target: OpenDialogs
        function onColorPickersCancelled() {
            if (dialog.visible)
                dialog.reject()
        }
    }
}

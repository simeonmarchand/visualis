import QtQuick
import QtQuick.Dialogs
import Visualis.Ui

// The app's colour picker. It's a ColorDialog that counts in OpenDialogs while it's open, so
// Main ignores the output keys (#280).
ColorDialog {
    id: dialog

    CountsAsOpen { open: dialog.visible }
}

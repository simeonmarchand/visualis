import QtQuick
import QtQuick.Dialogs
import Visualis.Ui

// The app's colour picker: a ColorDialog that counts in OpenDialogs while it's open, so the
// keys leave the output alone (#280).
ColorDialog {
    id: dialog

    onVisibleChanged: OpenDialogs.track(dialog, visible)
    Component.onDestruction: OpenDialogs.track(dialog, false)
}

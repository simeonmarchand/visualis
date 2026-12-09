import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Help → About Visualis (#260); in the app menu on macOS.
Dialog {
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    padding: Theme.xl
    standardButtons: Dialog.Ok

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }

    contentItem: ColumnLayout {
        spacing: Theme.xs

        Label {
            text: "Visualis"
            font: Theme.fontTitle
            color: Theme.textPrimary
        }
        Label {
            text: "Version " + Qt.application.version
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
        Label {
            text: "Free software under the GNU GPL, version 3."
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
    }
}

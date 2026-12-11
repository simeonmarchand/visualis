import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Help → About Visualis (#260); in the app menu on macOS.
VDialog {
    id: dialog
    preferredWidth: implicitWidth
    padding: Theme.xl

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

    footer: VDialogFooter {
        Item { Layout.fillWidth: true }

        VButton {
            text: "OK"
            variant: "primary"
            onClicked: dialog.accept()
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Shows the running export and its result, for File > Export Library… (#352) or one item's Export… (#430).
// Main asks for the folder first. An export is a readable copy that an import (#540) adds to any
// library. A backup is a copy that replaces the library when it is restored.
VDialog {
    id: dialog
    readonly property int status: LibraryExporter.status
    title: LibraryExporter.title
    iconName: status === LibraryExporter.Failed ? "alert-circle" : "folder"
    iconColor: status === LibraryExporter.Failed ? Theme.warning : Theme.accent
    preferredWidth: 520
    // The dialog stays open while an export runs. Cancel stops the export.
    closePolicy: LibraryExporter.running ? Popup.NoAutoClose : Popup.CloseOnEscape

    contentItem: ScrollView {
        implicitHeight: Math.min(reportText.implicitHeight, 320)
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        Label {
            id: reportText
            objectName: "exportLibraryReport"
            width: dialog.availableWidth
            text: LibraryExporter.report
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            visible: LibraryExporter.running
            onClicked: LibraryExporter.cancel()
        }
        VButton {
            text: "Show in Finder"
            variant: "secondary"
            visible: dialog.status === LibraryExporter.Done
            onClicked: LibraryExporter.showFolder()
        }

        Item { Layout.fillWidth: true }

        VButton {
            text: "Done"
            visible: !LibraryExporter.running
            onClicked: dialog.close()
        }
    }
}

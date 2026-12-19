pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// File > Export Library… (#352): shows the export running and what it did. Main asks for the
// folder first. An export is a readable copy that File > Import Library adds to any library; a backup is
// what a restore puts back in its place.
VDialog {
    id: dialog
    title: LibraryExporter.running ? "Exporting the library"
           : LibraryExporter.failed ? "Export failed"
           : LibraryExporter.folder === "" ? "Export cancelled" : "Library exported"
    iconName: LibraryExporter.failed ? "alert-circle" : "folder"
    iconColor: LibraryExporter.failed ? Theme.warning : Theme.accent
    preferredWidth: 520
    // A running export keeps the dialog up: Cancel stops it.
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
            text: LibraryExporter.running ? "Writing songs, services, templates, presentations and media. You can keep working meanwhile."
                                          : LibraryExporter.report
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
            visible: !LibraryExporter.running && LibraryExporter.folder !== ""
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

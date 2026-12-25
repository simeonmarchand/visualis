pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// File > Export Library… (#352), or the Export… of one item (#430), shows the export running and
// what it did. Main asks for the folder first. An export is a readable copy that an import (#540) adds to any library. A
// backup is what a restore puts back in the library's place.
VDialog {
    id: dialog
    readonly property int status: LibraryExporter.status
    readonly property string what: LibraryExporter.what   // "library", or the item's kind
    title: status === LibraryExporter.Running ? "Exporting the " + what
           : status === LibraryExporter.Failed ? "Export failed"
           : status === LibraryExporter.Cancelled ? "Export cancelled"
           : what.charAt(0).toUpperCase() + what.slice(1) + " exported"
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
            text: !LibraryExporter.running ? LibraryExporter.report
                  : dialog.what === "library" ? "Writing songs, services, templates, presentations and media. You can keep working meanwhile."
                  : "Writing the " + dialog.what + " and what it uses. You can keep working meanwhile."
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

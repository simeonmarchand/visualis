pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// File > Import Library… (#540) shows the import running and what it did. Main asks for the
// export's folder first. An import adds the export's songs, services, templates, presentations
// and media to this library and replaces nothing. Restoring a backup replaces the library.
VDialog {
    id: dialog
    readonly property int status: LibraryImporter.status
    title: status === LibraryImporter.Running ? "Importing a library"
           : status === LibraryImporter.Failed ? "Import failed"
           : status === LibraryImporter.Cancelled ? "Import cancelled" : "Library imported"
    iconName: status === LibraryImporter.Failed ? "alert-circle" : "folder"
    iconColor: status === LibraryImporter.Failed ? Theme.warning : Theme.accent
    preferredWidth: 520
    // An import can run during a service, so the live keys work while this dialog is open (#613).
    duringService: true
    // While an import runs, Cancel stops it. Hide, Esc and the close button only close the dialog, so the
    // operator can run the service. The import continues, and a banner shows it.
    closePolicy: Popup.CloseOnEscape
    // The import failed, stopped or left things out, so the operator has to see its report.
    readonly property bool needsLook: status !== LibraryImporter.Done || LibraryImporter.hasProblems
    property bool reportRead: false   // as in ExportDialog
    onOpened: reportRead = !LibraryImporter.running

    contentItem: ScrollView {
        implicitHeight: Math.min(reportText.implicitHeight, 320)
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        Label {
            id: reportText
            objectName: "importLibraryReport"
            width: dialog.availableWidth
            text: !LibraryImporter.running ? LibraryImporter.report
                  : (LibraryImporter.writing
                     ? "Adding the export's songs, services, templates, presentations and media to this library. Nothing already in it is replaced."
                     : "Reading the export and copying its media into this library.")
                    + " Hide this window to keep working. The import goes on, and a banner shows when it's done."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            visible: LibraryImporter.running
            onClicked: LibraryImporter.cancel()
        }
        VButton {
            objectName: "hideImportButton"
            text: "Hide"
            variant: "secondary"
            visible: LibraryImporter.running
            onClicked: dialog.close()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "jobDone"
            text: "Done"
            visible: !LibraryImporter.running
            onClicked: {
                dialog.reportRead = true
                dialog.close()
            }
        }
    }
}

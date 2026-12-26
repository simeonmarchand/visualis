pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Shows a running export and its result: File > Export Library… (#352), one item's Export… (#430) or its Export
// Slides as Images… (#606). Main asks for the folder first.
VDialog {
    id: dialog
    required property ExportJob job
    // Whether the dialog was closed while the export ran. ExportBanner then shows the export until this opens again.
    property bool hidden: false
    title: job.title
    iconName: job.status === ExportJob.Failed ? "alert-circle" : "folder"
    iconColor: job.status === ExportJob.Failed ? Theme.warning : Theme.accent
    preferredWidth: 520
    // An export can run and end during a service, so the live keys keep working while this is open.
    duringService: true
    // While an export runs, Cancel stops it. Hide, Esc and the close button close the dialog so the operator can
    // run the service. The export continues, and a banner shows it.
    closePolicy: Popup.CloseOnEscape
    onOpened: hidden = false
    onClosed: hidden = job.running

    // Opens the last export's report if the operator still has to see it, because a new export would replace it.
    // Returns whether it did.
    function showUnread(): bool {
        if (!hidden || !job.needsLook)
            return false
        open()
        return true
    }

    contentItem: ScrollView {
        implicitHeight: Math.min(reportText.implicitHeight, 320)
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        Label {
            id: reportText
            objectName: "exportReport"
            width: dialog.availableWidth
            text: dialog.job.running
                  ? dialog.job.report + "\nHide this window to keep working. The export goes on, and a banner shows when it's done."
                  : dialog.job.report
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            visible: dialog.job.running
            onClicked: dialog.job.cancel()
        }
        VButton {
            objectName: "hideExport"
            text: "Hide"
            variant: "secondary"
            visible: dialog.job.running
            onClicked: dialog.close()
        }
        VButton {
            text: "Show in Finder"
            variant: "secondary"
            visible: dialog.job.status === ExportJob.Done
            onClicked: dialog.job.showFolder()
        }

        Item { Layout.fillWidth: true }

        VButton {
            text: "Done"
            visible: !dialog.job.running
            onClicked: dialog.close()
        }
    }
}

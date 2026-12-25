pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Shows the running export of slides as pictures (#606) and its result. Main asks for the folder first.
VDialog {
    id: dialog
    readonly property int status: SlideExporter.status
    title: SlideExporter.title
    iconName: status === SlideExporter.Failed ? "alert-circle" : "folder"
    iconColor: status === SlideExporter.Failed ? Theme.warning : Theme.accent
    preferredWidth: 520
    // An export can run and end during a service, so the live keys keep working while this is open.
    duringService: true
    focus: true   // out of a text field, where the live keys would type
    // While an export runs, Cancel stops it and Hide closes the dialog so the operator can run the service.
    // The export goes on, and a banner shows it.
    closePolicy: SlideExporter.running ? Popup.NoAutoClose : Popup.CloseOnEscape

    contentItem: ScrollView {
        implicitHeight: Math.min(reportText.implicitHeight, 320)
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        Label {
            id: reportText
            objectName: "slideExportReport"
            width: dialog.availableWidth
            text: SlideExporter.running
                  ? SlideExporter.report + "\nHide this window to keep working. The export goes on, and a banner shows when it's done."
                  : SlideExporter.report
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            visible: SlideExporter.running
            onClicked: SlideExporter.cancel()
        }
        VButton {
            objectName: "hideSlideExport"
            text: "Hide"
            variant: "secondary"
            visible: SlideExporter.running
            onClicked: dialog.close()
        }
        VButton {
            text: "Show in Finder"
            variant: "secondary"
            visible: dialog.status === SlideExporter.Done
            onClicked: SlideExporter.showFolder()
        }

        Item { Layout.fillWidth: true }

        VButton {
            text: "Done"
            visible: !SlideExporter.running
            onClicked: dialog.close()
        }
    }
}

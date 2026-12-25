import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Shows an export whose dialog was hidden while it ran, and then how it ended. If the export stopped or left
// something out, the operator has to see its report, so only Details clears the banner.
VCallout {
    id: banner
    required property ExportDialog dialog
    readonly property ExportJob job: dialog.job

    Layout.fillWidth: true
    visible: dialog.hidden
    compact: true
    tone: job.needsLook ? "warning" : "neutral"
    icon: job.needsLook ? "alert-triangle" : "folder"
    text: job.summary

    VButton {
        objectName: "exportDetails"
        text: banner.job.running ? "Show" : "Details"
        variant: "ghost"
        compact: true
        focusPolicy: Qt.NoFocus
        onClicked: banner.dialog.open()
    }
    VButton {
        objectName: "exportOk"
        text: "OK"
        variant: "secondary"
        compact: true
        visible: !banner.job.running && !banner.job.needsLook
        focusPolicy: Qt.NoFocus
        onClicked: banner.dialog.hidden = false
    }
}

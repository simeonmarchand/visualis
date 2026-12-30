import QtQuick
import Visualis.Ui

// The service's report line. When the line has details, such as a deck report (#348), the
// Details… button opens them. The service pane and the sidebar's services page each show a
// ServiceReportLine.
ReportLine {
    id: line
    // The Details button and dialog append "Details" and "Dialog" to the name for their own objectNames.
    name: "serviceReport"
    text: ServiceList.report
    closable: !ServiceList.reportInProgress
    onClosed: ServiceList.clearReport()

    VButton {
        objectName: line.name + "Details"
        text: "Details…"
        variant: "ghost"
        compact: true
        focusPolicy: Qt.NoFocus
        visible: ServiceList.reportDetails !== ""
        onClicked: detailsDialog.open()
    }

    ImportReportDialog {
        id: detailsDialog
        objectName: line.name + "Dialog"
        title: "Report"
        report: ServiceList.reportDetails
    }
}

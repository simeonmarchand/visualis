import QtQuick.Layouts
import Visualis.Ui

// The service's report line, whose details can be a deck report (#348). Below it are the references that the
// operator typed and that weren't saved. No report can replace them (#635), and they're last so that a new
// report doesn't move them. The service pane and the sidebar's services page each show a ServiceReportLine.
ColumnLayout {
    id: lines
    // The report label's objectName, as in ReportLine. The unsaved references' line appends "Unsaved" to it.
    property string name: "serviceReport"

    spacing: Theme.sm
    visible: ServiceList.unsavedReferences !== "" || ServiceList.report !== ""

    ReportLine {
        name: lines.name
        Layout.fillWidth: true
        text: ServiceList.report
        details: ServiceList.reportDetails
        detailsTitle: "Report"
        closable: !ServiceList.reportInProgress
        onClosed: ServiceList.clearReport()
    }
    ReportLine {
        name: lines.name + "Unsaved"
        Layout.fillWidth: true
        text: ServiceList.unsavedReferences
        color: Theme.warning
        onClosed: ServiceList.clearUnsavedReferences()
    }
}

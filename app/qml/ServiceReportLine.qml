import QtQuick.Layouts
import Visualis.Ui

// The service's report line, whose details can be a deck report (#348), under the references that were typed
// and not saved, which no report can replace (#635). The service pane and the sidebar's services page each
// show a ServiceReportLine.
ColumnLayout {
    id: lines
    // The report label's objectName, as ReportLine's. The other line appends "Unsaved" to it.
    property string name: "serviceReport"

    spacing: Theme.sm
    visible: ServiceList.unsavedReferences !== "" || ServiceList.report !== ""

    ReportLine {
        name: lines.name + "Unsaved"
        Layout.fillWidth: true
        text: ServiceList.unsavedReferences
        color: Theme.warning
        onClosed: ServiceList.clearUnsavedReferences()
    }
    ReportLine {
        name: lines.name
        Layout.fillWidth: true
        text: ServiceList.report
        details: ServiceList.reportDetails
        detailsTitle: "Report"
        closable: !ServiceList.reportInProgress
        onClosed: ServiceList.clearReport()
    }
}

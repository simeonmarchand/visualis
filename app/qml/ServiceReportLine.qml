import Visualis.Ui

// The service's report line, whose details can be a deck report (#348). The service pane and the
// sidebar's services page each show a ServiceReportLine.
ReportLine {
    name: "serviceReport"
    text: ServiceList.report
    details: ServiceList.reportDetails
    detailsTitle: "Report"
    closable: !ServiceList.reportInProgress
    onClosed: ServiceList.clearReport()
}

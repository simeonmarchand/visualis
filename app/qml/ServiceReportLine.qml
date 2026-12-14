import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The service's report line. When the line has details, such as a deck report (#348), the
// Details… button opens them. The service pane and the sidebar's services page each show a
// ServiceReportLine.
RowLayout {
    id: line
    // The label's objectName. The Details button and dialog append "Details" and "Dialog" to it
    // for their own objectNames.
    property string name: "serviceReport"

    spacing: Theme.xs + 2
    visible: ServiceList.report !== ""

    Label {
        objectName: line.name
        Layout.fillWidth: true
        text: ServiceList.report
        wrapMode: Text.WordWrap
        font: Theme.fontCaption
        color: Theme.textSecondary
    }
    VButton {
        objectName: line.name + "Details"
        Layout.alignment: Qt.AlignTop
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

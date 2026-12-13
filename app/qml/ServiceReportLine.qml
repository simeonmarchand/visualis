import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The service's report line. When the line has details behind it, such as a deck's report
// (#348), Details… opens them. The service pane and the sidebar's services page each show one.
RowLayout {
    id: line
    // The label's objectName; the Details button and dialog take it with "Details" and "Dialog".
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

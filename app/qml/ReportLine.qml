import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// What the last action in a left-panel page did, with an × that closes it (#619). It hides when
// there's nothing to say.
ColumnLayout {
    id: line
    // The label's objectName. The ×, the Details button and its dialog append "Close", "Details" and
    // "Dialog" to it for their own.
    property string name: ""
    property alias text: label.text
    property alias color: label.color
    property alias maximumLineCount: label.maximumLineCount
    // The full text when `text` leaves something out, which Details… opens. "" for no button.
    property string details: ""
    property alias detailsTitle: detailsDialog.title
    // False while the text is progress, or a problem that closing it wouldn't end.
    property bool closable: true
    signal closed()

    spacing: Theme.xs
    visible: text !== ""

    // Closing the line moves the page into its place. The second click of a double-click on × must not
    // take the file or service that's under the pointer then.
    SecondClickFilter {
        item: line
        within: line
        open: line.text !== ""
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2

        Label {
            id: label
            objectName: line.name
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            elide: Text.ElideRight
            font: Theme.fontCaption
            color: Theme.textSecondary

            CopyTarget {
                anchors.fill: parent
                text: line.text
            }
        }
        VIconButton {
            objectName: line.name + "Close"
            Layout.alignment: Qt.AlignTop
            iconName: "x"
            iconSize: 14
            tooltipText: "Close this message"
            focusPolicy: Qt.NoFocus
            visible: line.closable
            onClicked: line.closed()
        }
    }
    VButton {
        objectName: line.name + "Details"
        text: "Details…"
        variant: "ghost"
        compact: true
        focusPolicy: Qt.NoFocus
        visible: line.details !== ""
        onClicked: detailsDialog.open()
    }

    ImportReportDialog {
        id: detailsDialog
        objectName: line.name + "Dialog"
        report: line.details
    }
}

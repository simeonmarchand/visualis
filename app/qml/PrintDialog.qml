pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Print… dialog for a service or a song (#432). It makes a PDF and opens it in the computer's PDF app,
// where the operator prints it. It keeps the item it was opened for, because the selection can change while
// it is open.
VDialog {
    id: dialog

    property int kind: SheetPrinter.Service
    property string itemId: ""
    property string itemTitle: ""

    function ask(kind: int, itemId: string, itemTitle: string) {
        SheetPrinter.reset()
        dialog.kind = kind
        dialog.itemId = itemId
        dialog.itemTitle = itemTitle
        wordsCheck.checked = false
        open()
    }

    readonly property string _pdfApp: Qt.platform.os === "osx" ? "Preview" : "your PDF app"

    title: "Print \"" + itemTitle + "\""
    iconName: "file-text"
    // The live keys work while the PDF is made and while the report shows (#613). Before that, Space is for the
    // check box.
    duringService: SheetPrinter.status !== SheetPrinter.Idle
    focus: true   // out of a text field, where the live keys would type
    onClosed: SheetPrinter.reset()   // stops a print that is still running

    // Closes once the PDF is open, unless there is a report to show.
    Connections {
        target: SheetPrinter
        enabled: dialog.visible
        function onChanged() {
            if (SheetPrinter.status === SheetPrinter.Done && SheetPrinter.report === "")
                dialog.close()
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.lg

        VCheckBox {
            id: wordsCheck
            objectName: "printWords"
            visible: dialog.kind === SheetPrinter.Service
            enabled: !SheetPrinter.running && SheetPrinter.status !== SheetPrinter.Done
            text: "Include the words"
        }
        Label {
            objectName: "printHint"
            Layout.fillWidth: true
            text: "Visualis makes a PDF and opens it in " + dialog._pdfApp + ". Print it from there. The keys and a clicker "
                  + "go to " + dialog._pdfApp + " until you click Visualis again."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
        VCallout {
            objectName: "printReport"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            Layout.maximumHeight: 200   // a long report scrolls
            text: SheetPrinter.report
        }
    }

    footer: VDialogFooter {
        Item { Layout.fillWidth: true }

        VButton {
            objectName: "printCancel"
            text: SheetPrinter.status === SheetPrinter.Done ? "Done" : "Cancel"
            variant: "secondary"
            onClicked: dialog.close()
        }
        VButton {
            objectName: "printOpenPdf"
            text: "Open PDF"
            variant: "primary"
            visible: SheetPrinter.status !== SheetPrinter.Done
            enabled: !SheetPrinter.running
            onClicked: SheetPrinter.print(dialog.kind, dialog.itemId, wordsCheck.checked)
        }
    }
}

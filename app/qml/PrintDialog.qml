pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Print… for a service or a song (#432). It makes a PDF and opens it in the computer's PDF app, where the
// operator prints it. It keeps the item it was opened for, because the selection can change meanwhile.
VDialog {
    id: dialog

    property bool isService: false
    property string itemId: ""
    property string itemTitle: ""

    function askService(serviceId: string, title: string) {
        _ask(true, serviceId, title)
    }
    function askSong(songId: string, title: string) {
        _ask(false, songId, title)
    }
    function _ask(service: bool, id: string, title: string) {
        SheetPrinter.reset()
        isService = service
        itemId = id
        itemTitle = title
        wordsCheck.checked = false
        _opened = false
        open()
    }

    // The PDF is open, but the dialog stays to show the note.
    property bool _opened: false
    readonly property string _pdfApp: Qt.platform.os === "osx" ? "Preview" : "your PDF app"

    title: "Print \"" + itemTitle + "\""
    iconName: "file-text"
    onClosed: SheetPrinter.reset()   // stops a print that is still running

    Connections {
        target: SheetPrinter
        enabled: dialog.visible
        function onOpened() {
            if (SheetPrinter.note === "")
                dialog.close()
            else
                dialog._opened = true
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.lg

        VCheckBox {
            id: wordsCheck
            objectName: "printWords"
            visible: dialog.isService
            enabled: !SheetPrinter.running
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
            objectName: "printProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: SheetPrinter.problem !== "" ? SheetPrinter.problem : dialog._opened ? SheetPrinter.note : ""
        }
    }

    footer: VDialogFooter {
        Item { Layout.fillWidth: true }

        VButton {
            objectName: "printCancel"
            text: dialog._opened ? "Done" : "Cancel"
            variant: "secondary"
            onClicked: dialog.close()
        }
        VButton {
            objectName: "printOpenPdf"
            text: "Open PDF"
            variant: "primary"
            visible: !dialog._opened
            enabled: !SheetPrinter.running
            onClicked: {
                if (dialog.isService)
                    SheetPrinter.printService(dialog.itemId, wordsCheck.checked)
                else
                    SheetPrinter.printSong(dialog.itemId)
            }
        }
    }
}

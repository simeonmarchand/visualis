import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The dialog for File > Import PowerPoint… (#342). It says where decks are added and whether
// LibreOffice is installed, which non-PDF decks need (plan 5.7). A PDF deck needs no converter (#344).
VDialog {
    id: dialog

    readonly property bool missing: ConverterCheck.status === ConverterCheck.Missing
    readonly property bool found: ConverterCheck.status === ConverterCheck.Found
    // deckExtensions() in core/deck/deckconvert.cpp lists the deck types LibreOffice converts.
    readonly property string deckFormats: "PowerPoint, Keynote and OpenDocument"

    title: "Import PowerPoint"
    onAboutToShow: ConverterCheck.search()   // again each time, so a converter installed since is found

    contentItem: ColumnLayout {
        spacing: Theme.sm

        Label {
            objectName: "converterHowToAdd"
            Layout.fillWidth: true
            text: "To add a deck to a service, choose Presentation… from the service's + menu, "
                  + "or drop the file on the service."
            font: Theme.fontBody
            color: Theme.textPrimary
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "converterSearching"
            visible: ConverterCheck.status === ConverterCheck.Searching
            Layout.fillWidth: true
            text: "Looking for a converter…"
            font: Theme.fontBody
            color: Theme.textSecondary
        }
        Label {
            objectName: "converterMissing"
            visible: dialog.missing
            Layout.fillWidth: true
            text: dialog.deckFormats + " decks need LibreOffice, which is free. Download it "
                  + "from libreoffice.org and install it. A PDF of the deck needs no converter."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "converterFound"
            visible: dialog.found
            Layout.fillWidth: true
            text: ConverterCheck.name
                  + (ConverterCheck.version !== "" ? " " + ConverterCheck.version : "")
                  + " converts " + dialog.deckFormats + " decks."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
        Label {
            visible: dialog.found
            Layout.fillWidth: true
            text: ConverterCheck.path
            font: Theme.fontCaption
            color: Theme.textTertiary
            elide: Text.ElideMiddle
        }
    }

    footer: VDialogFooter {
        Item { Layout.fillWidth: true }

        VButton {
            text: dialog.found ? "OK" : "Close"
            variant: dialog.found ? "primary" : "secondary"
            onClicked: dialog.reject()
        }
        VButton {
            objectName: "downloadLibreOffice"
            visible: dialog.missing
            text: "Download LibreOffice"
            variant: "primary"
            onClicked: Qt.openUrlExternally("https://www.libreoffice.org/download/download-libreoffice/")
        }
    }
}

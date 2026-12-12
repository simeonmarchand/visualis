import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// File > Import PowerPoint… (#342). The dialog looks for the converter that deck import needs
// (plan 5.7). When it finds none, it says what to install and where. #343 adds deck conversion.
VDialog {
    id: dialog

    readonly property bool missing: ConverterCheck.status === ConverterCheck.Missing
    readonly property bool found: ConverterCheck.status === ConverterCheck.Found

    title: missing ? "Install LibreOffice to import PowerPoint" : "Import PowerPoint"
    onAboutToShow: ConverterCheck.search()   // again each time, so a converter installed since is found

    contentItem: ColumnLayout {
        spacing: Theme.sm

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
            text: "Visualis converts PowerPoint decks with LibreOffice, which is free. Download it from "
                  + "libreoffice.org and install it, then choose Import PowerPoint again."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "converterFound"
            visible: dialog.found
            Layout.fillWidth: true
            text: "Visualis will convert decks with " + ConverterCheck.name
                  + (ConverterCheck.version !== "" ? " " + ConverterCheck.version : "")
                  + ". Converting decks isn't built yet."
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

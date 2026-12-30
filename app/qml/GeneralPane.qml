pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The General pane of Settings (#261) holds defaults that are set once and left alone: the
// library's folder (#353), how stills fill the outputs, the church logo that go to logo shows
// (#360), and the folders searched for missing media files (#421).
ScrollView {
    id: pane
    objectName: "generalPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        VSectionHeader {
            Layout.fillWidth: true
            title: "Library"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                objectName: "libraryFolder"
                Layout.fillWidth: true
                text: SongLibrary.folder !== "" ? SongLibrary.folder : "No library open"
                font: Theme.fontBody
                color: Theme.textPrimary
                elide: Text.ElideMiddle
            }
            VButton {
                objectName: "changeLibraryFolder"
                text: "Change…"
                iconName: "folder"
                compact: true
                onClicked: libraryFolderDialog.open()
            }
        }

        Label {
            objectName: "libraryFolderReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: LibraryLocation.report
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }

        // Stays while the library is in that folder, even after the operator dismisses the banner (#630).
        Label {
            objectName: "syncedFolderWarning"
            Layout.fillWidth: true
            visible: text !== ""
            text: SyncedFolderWarning.text
            font: Theme.fontCaption
            color: Theme.warning
            wrapMode: Text.WordWrap
        }

        Label {
            objectName: "mediaDownloadStatus"
            Layout.fillWidth: true
            visible: text !== ""
            text: MediaDownload.text
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: "This Mac's songs, services, media and templates. Choosing a folder with a library in it opens that library; choosing another folder starts a new, empty library there, or in a Visualis folder inside it. The library you leave stays where it is."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Backgrounds"
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.md
            rowSpacing: Theme.sm

            Label {
                text: "Still scaling"
                font: Theme.fontBody
                color: Theme.textSecondary
            }
            VComboBox {
                id: fillModeCombo
                objectName: "backgroundFillMode"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                model: [{ text: "Fill", value: "fill" }, { text: "Fit", value: "fit" }]
                textRole: "text"
                valueRole: "value"
                function fillIndex(): int { return count > 0 ? indexOfValue(BackgroundPlayer.fillMode) : -1 }
                currentIndex: fillIndex()
                onActivated: {
                    BackgroundPlayer.fillMode = currentValue
                    currentIndex = Qt.binding(fillModeCombo.fillIndex)
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Fill covers the output and crops the edges of a still that's another shape. Fit shows all of it, with bars. To set one image or video differently, right-click it in the media pane."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Logo"
        }

        RowLayout {
            id: logoRow
            Layout.fillWidth: true
            spacing: Theme.sm

            // The logo's asset in the form MediaLibrary.assets uses, or {} when no logo is set or its asset is gone.
            readonly property var logo: MediaLibrary.revision >= 0 ? MediaLibrary.asset(ChurchLogo.assetId) : ({})

            Image {
                objectName: "logoThumbnail"
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                visible: source.toString() !== ""
                source: logoRow.logo.thumbnail ?? ""
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }

            VButton {
                objectName: "chooseLogo"
                Layout.fillWidth: true
                text: ChurchLogo.assetId === "" ? "Choose logo…"
                    : logoRow.logo.id === undefined ? "Logo missing: choose…" : "Change logo…"
                iconName: "image"
                compact: true
                onClicked: logoPicker.pick(ChurchLogo.assetId, id => ChurchLogo.choose(id))
            }
        }

        Label {
            objectName: "logoReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: ChurchLogo.report
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: "Go to Logo (F12 or L, or the Logo button in Show) shows it on the audience output over everything, until the next slide."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Song credits"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.md

            Label {
                text: "CCLI license number"
                font: Theme.fontBody
                color: Theme.textSecondary
            }
            TextField {
                objectName: "ccliLicense"
                Layout.fillWidth: true
                text: CcliLicense.number
                placeholderText: CcliLicense.readProblem === "" ? "None" : "Unknown"
                maximumLength: CcliLicense.maxLength
                // The number when typing began, or null while nobody is typing.
                property var numberBefore: null
                // The saved number can be read late (#611). It must not replace what's being typed, so typing
                // ends the binding.
                onTextEdited: {
                    if (numberBefore === null)
                        numberBefore = CcliLicense.number
                    text = text
                }
                // The field always ends up showing the stored number. When a number is refused,
                // the report holds the reason.
                onEditingFinished: {
                    if (text !== (numberBefore ?? CcliLicense.number))
                        CcliLicense.setNumber(text)
                    numberBefore = null
                    text = Qt.binding(() => CcliLicense.number)
                }
            }
        }

        Label {
            objectName: "ccliLicenseReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: CcliLicense.report
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: "A lyrics template with its credit line on shows it after each song's CCLI song number. Turn the credit line on in Templates."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Missing media"
        }

        Repeater {
            model: MissingMediaSearch.folders

            RowLayout {
                id: folderRow
                required property string modelData
                required property int index
                Layout.fillWidth: true
                spacing: Theme.sm

                Label {
                    Layout.fillWidth: true
                    text: folderRow.modelData
                    font: Theme.fontBody
                    color: Theme.textPrimary
                    elide: Text.ElideMiddle
                }
                VIconButton {
                    objectName: "searchFolderRemove" + folderRow.index
                    iconName: "x"
                    tooltipText: "Stop searching this folder"
                    onClicked: MissingMediaSearch.removeFolder(folderRow.modelData)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            VButton {
                objectName: "addSearchFolder"
                Layout.fillWidth: true
                text: "Add folder…"
                iconName: "folder"
                compact: true
                onClicked: searchFolderDialog.open()
            }
            VButton {
                objectName: "searchMissingMedia"
                Layout.fillWidth: true
                text: MissingMediaSearch.searching ? "Searching…" : "Search now"
                iconName: "search"
                compact: true
                enabled: MissingMediaSearch.canSearch
                onClicked: MissingMediaSearch.searchLibrary()
            }
        }

        Label {
            objectName: "missingSearchReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: MissingMediaSearch.report
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: "When a media file is missing from the library, Visualis looks in these folders and their subfolders for a file with the same name. It puts the file back only if it's exactly the one that was imported. This runs after each media check, or now with Search now."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }
    }

    BackgroundPicker {
        id: logoPicker
        objectName: "logoPicker"
        title: "Choose Logo"
        imagesOnly: true
    }

    FolderDialog {
        id: libraryFolderDialog
        objectName: "libraryFolderDialog"
        title: "Choose the library's folder"
        onAccepted: LibraryLocation.useChosen(selectedFolder)
    }

    FolderDialog {
        id: searchFolderDialog
        objectName: "searchFolderDialog"
        title: "Choose a folder to search for missing media"
        onAccepted: MissingMediaSearch.addFolder(selectedFolder)
    }
}

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The first-run setup (#353): where the library goes, then which display each output uses. It
// asks nothing church-specific. Planning Center, Bible keys and MIDI are set up when first used.
// It also asks for the library's folder when the remembered one holds no library at launch.
// Main opens the folder dialog, which needs a window this popup doesn't have.
VDialog {
    id: dialog
    objectName: "firstRunDialog"

    signal chooseFolderRequested()

    readonly property int step: LibraryLocation.step
    readonly property bool choosingLibrary: step === LibraryLocation.ChooseLibrary || step === LibraryLocation.LibraryMissing
    // A library is missing, and the offered folder doesn't hold one either. Using that folder starts an empty
    // library, and the dialog says so.
    readonly property bool offersEmpty: step === LibraryLocation.LibraryMissing && !LibraryLocation.offeredHoldsLibrary
    readonly property bool missingIsOffered: step === LibraryLocation.LibraryMissing
                                             && LibraryLocation.missingFolder === LibraryLocation.offeredFolder

    title: step === LibraryLocation.ChooseDisplays ? "Choose the displays"
           : step === LibraryLocation.LibraryMissing ? "Library not found" : "Welcome to Visualis"
    iconName: step === LibraryLocation.LibraryMissing ? "alert-circle" : "folder"
    iconColor: step === LibraryLocation.LibraryMissing ? Theme.warning : Theme.accent
    preferredWidth: 520
    closable: false
    closePolicy: Popup.NoAutoClose

    onStepChanged: step === LibraryLocation.None ? close() : open()
    Component.onCompleted: if (step !== LibraryLocation.None) open()

    contentItem: ColumnLayout {
        spacing: Theme.md

        ColumnLayout {
            visible: dialog.choosingLibrary
            Layout.fillWidth: true
            spacing: Theme.md

            Label {
                Layout.fillWidth: true
                text: dialog.step === LibraryLocation.LibraryMissing
                      ? "There's no library at " + LibraryLocation.missingFolder + ". If it moved, or it's on a drive"
                        + " that isn't connected, choose its folder. "
                        + (dialog.missingIsOffered ? "Otherwise start an empty library there."
                           : dialog.offersEmpty ? "Otherwise start an empty library in the folder below."
                                                : "There's a library in the folder below. Use it if it's the right one.")
                      : "Choose where this Mac keeps its library of songs, services, media and templates."
                font: Theme.fontBody
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
            }

            Label {
                objectName: "firstRunOfferedFolder"
                visible: !dialog.missingIsOffered
                Layout.fillWidth: true
                text: LibraryLocation.offeredFolder
                font: Theme.fontBodyMedium
                color: Theme.textPrimary
                elide: Text.ElideMiddle
            }

            Label {
                Layout.fillWidth: true
                text: "To bring a library from another Mac, copy its folder here and choose it, or restore a"
                      + " backup in Settings > Backup once this library is open. You can change the folder later"
                      + " in Settings > General."
                font: Theme.fontCaption
                color: Theme.textTertiary
                wrapMode: Text.WordWrap
            }
        }

        ColumnLayout {
            visible: !dialog.choosingLibrary
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                Layout.fillWidth: true
                text: OutputController.displays.length === 0
                      ? "Only this screen is connected. Once a projector or TV is connected, the audience and"
                        + " stage outputs go on it. Settings > Displays chooses which."
                      : "The audience and stage outputs take a free display unless you choose one. The livestream"
                        + " output is off until you give it a display. Settings > Displays changes these later."
                font: Theme.fontBody
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
            }

            Repeater {
                model: OutputController.displays.length > 0 ? OutputController.roles : []

                delegate: RowLayout {
                    id: outputRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.md

                    Label {
                        Layout.preferredWidth: 110
                        text: outputRow.modelData.title
                        font: Theme.fontBody
                        color: Theme.textSecondary
                    }
                    OutputDisplayChoice {
                        Layout.fillWidth: true
                        output: outputRow.modelData
                    }
                }
            }
        }

        // A cloud service syncs the folder the operator just chose (#630). The setup continues anyway.
        VCallout {
            objectName: "firstRunSyncedFolder"
            Layout.fillWidth: true
            visible: !dialog.choosingLibrary && text !== ""
            icon: "alert-triangle"
            text: SyncedFolderWarning.textWithFolder
        }

        Label {
            objectName: "firstRunReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: LibraryLocation.report
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }
    }

    footer: VDialogFooter {
        VButton {
            objectName: "firstRunChooseFolder"
            visible: dialog.choosingLibrary
            text: "Choose Another Folder…"
            variant: "secondary"
            onClicked: dialog.chooseFolderRequested()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "firstRunUseOffered"
            visible: dialog.choosingLibrary
            text: dialog.offersEmpty ? "Start an Empty Library Here" : "Use This Folder"
            // A stale offer turns this button into the one that starts an empty library (#630). The second click
            // of a double-click must not press that one.
            enabled: !offerChange.running
            onClicked: LibraryLocation.useOffered()

            Timer {
                id: offerChange
                interval: Application.styleHints.mouseDoubleClickInterval
            }
            Connections {
                target: LibraryLocation
                function onOfferChanged() { offerChange.restart() }
            }
        }
        VButton {
            objectName: "firstRunStart"
            visible: !dialog.choosingLibrary
            text: "Start"
            onClicked: LibraryLocation.finishSetup()
        }
    }
}

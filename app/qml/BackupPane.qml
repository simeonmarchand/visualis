pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The Backup pane of Settings (#350): where the library is backed up, how often, and how many
// backups are kept. File > Back Up Library Now brings it up too.
ScrollView {
    id: pane
    objectName: "backupPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        VSectionHeader {
            Layout.fillWidth: true
            title: "Backup folder"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                objectName: "backupFolder"
                Layout.fillWidth: true
                text: LibraryBackup.folder !== "" ? LibraryBackup.folder : "None chosen"
                font: Theme.fontBody
                color: LibraryBackup.folder !== "" ? Theme.textPrimary : Theme.textTertiary
                elide: Text.ElideMiddle
            }
            VButton {
                objectName: "chooseBackupFolder"
                text: LibraryBackup.folder !== "" ? "Change…" : "Choose…"
                iconName: "folder"
                compact: true
                onClicked: backupFolderDialog.open()
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Choose a folder on another drive or in a synced cloud folder, so a copy survives if this Mac doesn't. Visualis keeps its backups in a \"Visualis Backups\" folder inside it."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Schedule"
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.md
            rowSpacing: Theme.sm

            Label {
                text: "Back up"
                font: Theme.fontBody
                color: Theme.textSecondary
            }
            VComboBox {
                id: scheduleCombo
                objectName: "backupSchedule"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                model: [{ text: "Only when asked", value: "off" }, { text: "Daily", value: "daily" }, { text: "Weekly", value: "weekly" }]
                textRole: "text"
                valueRole: "value"
                function scheduleIndex(): int { return count > 0 ? indexOfValue(LibraryBackup.schedule) : -1 }
                currentIndex: scheduleIndex()
                onActivated: {
                    LibraryBackup.schedule = currentValue
                    currentIndex = Qt.binding(scheduleCombo.scheduleIndex)
                }
            }

            Label {
                text: "Backups kept"
                font: Theme.fontBody
                color: Theme.textSecondary
            }
            VStepper {
                objectName: "backupKeep"
                from: 1
                to: LibraryBackup.maxKeep
                value: LibraryBackup.keep
                onValueEdited: next => LibraryBackup.keep = next
            }
        }

        Label {
            Layout.fillWidth: true
            text: "A scheduled backup runs while Visualis is open, and waits while a slide or a background is on an output. After each backup the oldest go, so this many are kept."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Back up now"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                objectName: "lastBackup"
                Layout.fillWidth: true
                text: LibraryBackup.lastBackup !== "" ? "Last backup: " + LibraryBackup.lastBackup : "No backups yet"
                font: Theme.fontBody
                color: Theme.textSecondary
                elide: Text.ElideRight
            }
            VButton {
                objectName: "backUpNow"
                text: LibraryBackup.running ? "Backing up…" : "Back Up Now"
                iconName: "copy"
                compact: true
                enabled: LibraryBackup.canBackUp
                onClicked: LibraryBackup.backUpNow()
            }
        }

        Label {
            objectName: "backupReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: LibraryBackup.report
            font: Theme.fontCaption
            color: LibraryBackup.failed ? Theme.danger : Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    FolderDialog {
        id: backupFolderDialog
        objectName: "backupFolderDialog"
        title: "Choose a folder for library backups"
        onAccepted: LibraryBackup.setFolder(selectedFolder)
    }
}

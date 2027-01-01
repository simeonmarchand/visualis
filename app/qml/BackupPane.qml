pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The Backup pane of Settings (#350). It sets the backup folder, the schedule and the number of
// backups kept, and restores the library from a backup in the folder (#351). File > Back Up
// Library Now also opens it.
ScrollView {
    id: pane
    objectName: "backupPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    readonly property string changeFolderText: LibraryBackup.folder !== "" ? "Change…" : "Choose…"

    VMenu {
        id: folderMenu
        objectName: "backupFolderMenu"
        VMenuItem {
            objectName: "chooseBackupFolderItem"
            text: pane.changeFolderText
            onTriggered: backupFolderDialog.open()
        }
        VMenuItem {
            objectName: "backUpNowItem"
            text: "Back Up Now"
            enabled: LibraryBackup.canBackUp
            onTriggered: LibraryBackup.backUpNow()
        }
    }
    VMenu {
        id: backupMenu
        objectName: "backupMenu"
        property string path: ""
        VMenuItem {
            objectName: "restoreBackupItem"
            text: "Restore…"
            enabled: LibraryRestore.canRestore
            onTriggered: LibraryRestore.inspect(backupMenu.path)
        }
    }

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

                MenuTarget {
                    anchors.fill: parent
                    key: "backupFolder"
                    menuFor: () => folderMenu
                }
            }
            VButton {
                objectName: "chooseBackupFolder"
                text: pane.changeFolderText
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
            text: "A scheduled backup runs while Visualis is open, and waits while a slide, a background or a prop is on an output. After each backup the oldest go, so this many are kept."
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

        VSectionHeader {
            Layout.fillWidth: true
            title: "Restore"
        }

        Label {
            Layout.fillWidth: true
            visible: LibraryBackup.backups.length === 0
            text: LibraryBackup.folder !== "" ? "This folder has no backups." : "Choose the backup folder to see its backups."
            font: Theme.fontBody
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: LibraryBackup.backups

            Item {
                id: backupRow
                required property var modelData
                required property int index
                objectName: "backup" + index
                Layout.fillWidth: true
                implicitHeight: backupColumns.implicitHeight

                RowLayout {
                    id: backupColumns
                    anchors.fill: parent
                    spacing: Theme.sm

                    Label {
                        Layout.fillWidth: true
                        text: backupRow.modelData.created
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: text !== ""
                        text: backupRow.modelData.beforeRestore ? "Before a restore"
                              : SongLibrary.folder === "" ? ""
                              : backupRow.modelData.thisLibrary ? "This library" : "Another library"
                        font: Theme.fontCaption
                        color: Theme.textTertiary
                    }
                    VButton {
                        objectName: "restoreBackup" + backupRow.index
                        text: "Restore…"
                        compact: true
                        enabled: LibraryRestore.canRestore
                        onClicked: LibraryRestore.inspect(backupRow.modelData.path)
                    }
                }

                MenuTarget {
                    anchors.fill: parent
                    key: "backup:" + backupRow.modelData.path
                    menuFor: () => {
                        backupMenu.path = backupRow.modelData.path
                        return backupMenu
                    }
                }
            }
        }

        Label {
            objectName: "restoreReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: LibraryRestore.running ? LibraryRestore.status : LibraryRestore.report
            font: Theme.fontCaption
            color: LibraryRestore.failed && !LibraryRestore.running ? Theme.danger : Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: SongLibrary.folder !== ""
                  ? "Restoring replaces the library on this Mac with the backup. Visualis backs up the library first, so restoring that backup undoes it. Another library's backups are there to move a library to this Mac."
                  : "Restoring replaces the unopenable library on this Mac with the backup. Visualis moves the unopenable database aside in the library folder first, so nothing is deleted."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }
    }

    ConfirmDialog {
        id: restoreConfirm
        objectName: "restoreConfirm"
        title: "Restore the library"
        message: LibraryRestore.confirmation
        acceptText: "Restore"
        acceptVariant: "danger"
        onAccepted: LibraryRestore.restore()
        onRejected: LibraryRestore.cancel()
    }

    // The pane reads the backup in the background, so the operator may have left before it has a question to
    // ask. The question would then open over another tab, or behind the operator window, where it would block
    // the output keys (#614).
    Connections {
        target: LibraryRestore
        function onConfirmationChanged() {
            if (LibraryRestore.confirmation === "")
                restoreConfirm.close()
            else if (pane.visible && pane.Window.active)
                restoreConfirm.open()
            else
                LibraryRestore.cancelUnasked()
        }
    }

    FolderDialog {
        id: backupFolderDialog
        objectName: "backupFolderDialog"
        title: "Choose a folder for library backups"
        onAccepted: LibraryBackup.setFolder(selectedFolder)
    }
}

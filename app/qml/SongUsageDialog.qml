pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// File > Song Usage Report… (#378) lists the songs the audience was shown in a range of days, one row
// per song. Clicking a row lists the song's uses. The operator can remove a use there, such as one
// from a rehearsal.
VDialog {
    id: dialog
    title: "Song Usage Report"
    iconName: "music"
    preferredWidth: 720
    squeezedHeight: 360

    // The id of the song whose uses are listed. An id, because a removal rebuilds the rows.
    property string openSong: ""

    function start() {
        openSong = ""
        SongUsageReport.reset()
        showRange()
        open()
    }

    function showRange() {
        fromField.text = SongUsageReport.from
        toField.text = SongUsageReport.to
    }

    component DateField: TextField {
        id: field
        implicitWidth: 110
        implicitHeight: 30
        font: Theme.fontBody
        color: Theme.textPrimary
        placeholderText: "2026-12-20"
        placeholderTextColor: Theme.textTertiary
        selectionColor: Theme.accentMuted
        selectedTextColor: Theme.textPrimary
        selectByMouse: true
        maximumLength: 10
        onEditingFinished: SongUsageReport.setRange(fromField.text, toField.text)

        background: Rectangle {
            radius: Theme.radiusSm
            color: Theme.bgPanel
            border.width: field.activeFocus ? 1.5 : 1
            border.color: field.activeFocus ? Theme.accent : field.hovered ? Theme.borderStrong : Theme.borderDefault
        }
    }

    FileDialog {
        id: csvDialog
        objectName: "songUsageCsvDialog"
        title: "Save the song usage as CSV"
        fileMode: FileDialog.SaveFile
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        defaultSuffix: "csv"
        nameFilters: ["CSV files (*.csv)"]
        onAccepted: SongUsageReport.saveCsv(selectedFile)
    }

    DeleteConfirm {
        id: removeConfirm
        objectName: "songUsageRemoveConfirm"
        property string entryId: ""
        title: "Remove this use?"
        acceptText: "Remove"
        onAccepted: SongUsageReport.remove(entryId)
    }

    // `use` is one of the song's entries.
    function askToRemove(title: string, use: var) {
        removeConfirm.entryId = use.id
        removeConfirm.message = "“" + title + "”, " + use.text
                                + ".\n\nThis removes every time the song was shown that day "
                                + (use.inService ? "in that service" : "outside a service")
                                + ", not only the first. If the congregation sang it too, keep the entry. It counts once either way. "
                                + "You can't undo this."
        removeConfirm.open()
    }
    function toggleDates(songId: string) { openSong = openSong === songId ? "" : songId }

    VMenu {
        id: songMenu
        objectName: "songUsageSongMenu"
        property string songId: ""
        property string copied: ""
        VMenuItem {
            objectName: "songUsageCopy"
            text: "Copy"
            onTriggered: Clipboard.copy(songMenu.copied)
        }
        VMenuItem {
            objectName: "songUsageCopyAll"
            text: "Copy All"
            onTriggered: Clipboard.copy(SongUsageReport.allText())
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "songUsageDates"
            text: dialog.openSong === songMenu.songId ? "Hide Its Dates" : "Show Its Dates"
            onTriggered: dialog.toggleDates(songMenu.songId)
        }
    }
    VMenu {
        id: useMenu
        objectName: "songUsageUseMenu"
        property string songTitle: ""
        property var use: null   // as in the song's entries
        VMenuItem {
            objectName: "songUsageRemoveUse"
            text: "Remove…"
            onTriggered: dialog.askToRemove(useMenu.songTitle, useMenu.use)
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label { text: "From"; font: Theme.fontBody; color: Theme.textPrimary }
            DateField { id: fromField; objectName: "songUsageFrom" }
            Label { text: "to"; font: Theme.fontBody; color: Theme.textPrimary }
            DateField { id: toField; objectName: "songUsageTo" }
            Label {
                objectName: "songUsageSummary"
                Layout.fillWidth: true
                text: SongUsageReport.summary
                font: Theme.fontCaption
                color: Theme.textSecondary
                horizontalAlignment: Text.AlignRight
                wrapMode: Text.WordWrap
            }
        }

        VCallout {
            objectName: "songUsageProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: SongUsageReport.problem
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: 360
            radius: Theme.radiusSm
            color: Theme.bgPanel
            border.width: 1
            border.color: Theme.borderSubtle

            Label {
                objectName: "songUsageEmpty"
                anchors.centerIn: parent
                width: parent.width - Theme.xl * 2
                visible: SongUsageReport.songs.length === 0
                text: "No songs in these dates. A song is recorded once its lyrics have been on the audience display for 10 seconds."
                font: Theme.fontBody
                color: Theme.textSecondary
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            ListView {
                id: songList
                objectName: "songUsageSongs"
                anchors.fill: parent
                anchors.margins: Theme.xs
                clip: true
                spacing: 2
                model: SongUsageReport.songs
                ScrollBar.vertical: VScrollBar {}

                delegate: ColumnLayout {
                    id: songRow
                    required property var modelData
                    required property int index
                    readonly property bool opened: dialog.openSong === modelData.songId
                    width: ListView.view ? ListView.view.width : 0
                    spacing: 0

                    ItemDelegate {
                        id: songButton
                        objectName: "songUsageSong" + songRow.index
                        Layout.fillWidth: true
                        padding: Theme.sm
                        rightPadding: Theme.lg
                        hoverEnabled: true
                        onClicked: dialog.toggleDates(songRow.modelData.songId)

                        MenuTarget {
                            anchors.fill: parent
                            key: "songUsage:" + songRow.modelData.songId
                            menuFor: () => {
                                songMenu.songId = songRow.modelData.songId
                                songMenu.copied = SongUsageReport.rowText(songRow.index)
                                return songMenu
                            }
                        }

                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: songButton.down ? Theme.bgSurfacePressed
                                 : songButton.hovered || songRow.opened ? Theme.bgSurfaceHover : "transparent"
                            border.width: songButton.visualFocus ? 1 : 0
                            border.color: Theme.accent
                        }

                        contentItem: RowLayout {
                            spacing: Theme.sm

                            VIcon {
                                name: songRow.opened ? "chevron-down" : "chevron-right"
                                size: 14
                                color: Theme.textSecondary
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: songRow.modelData.title
                                    textFormat: Text.PlainText
                                    font: Theme.fontBodyMedium
                                    color: Theme.textPrimary
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    text: songRow.modelData.authors
                                    textFormat: Text.PlainText
                                    font: Theme.fontCaption
                                    color: Theme.textSecondary
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: songRow.modelData.dates
                                    font: Theme.fontCaption
                                    color: Theme.textSecondary
                                    elide: Text.ElideRight
                                }
                            }
                            VBadge {
                                objectName: "songUsageNoNumber" + songRow.index
                                visible: songRow.modelData.ccliNumber === ""
                                text: "No CCLI number"
                                tone: "warning"
                            }
                            Label {
                                visible: songRow.modelData.ccliNumber !== ""
                                text: "CCLI " + songRow.modelData.ccliNumber
                                textFormat: Text.PlainText
                                font: Theme.fontBody
                                color: Theme.textPrimary
                            }
                            Label {
                                Layout.preferredWidth: 60
                                text: songRow.modelData.uses === 1 ? "1 time" : songRow.modelData.uses + " times"
                                font: Theme.fontBody
                                color: Theme.textPrimary
                                horizontalAlignment: Text.AlignRight
                            }
                        }
                    }

                    Repeater {
                        model: songRow.opened ? songRow.modelData.entries : []

                        delegate: Item {
                            id: useRow
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.xl + Theme.sm
                            Layout.rightMargin: Theme.lg
                            implicitHeight: useColumns.implicitHeight

                            RowLayout {
                                id: useColumns
                                anchors.fill: parent
                                spacing: Theme.sm

                                Label {
                                    Layout.fillWidth: true
                                    text: useRow.modelData.text
                                    textFormat: Text.PlainText
                                    font: Theme.fontBody
                                    color: Theme.textSecondary
                                    elide: Text.ElideRight
                                }
                                VIconButton {
                                    objectName: "songUsageRemove" + songRow.index + "_" + useRow.index
                                    iconName: "trash"
                                    tooltipText: "Remove this use"
                                    onClicked: dialog.askToRemove(songRow.modelData.title, useRow.modelData)
                                }
                            }

                            MenuTarget {
                                anchors.fill: parent
                                key: "songUse:" + useRow.modelData.id
                                menuFor: () => {
                                    useMenu.songTitle = songRow.modelData.title
                                    useMenu.use = useRow.modelData
                                    return useMenu
                                }
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Add a missing number in the song's CCLI # field in Edit, and it shows here for past uses too. This list isn't sent to CCLI."
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    footer: VDialogFooter {
        VButton {
            objectName: "songUsageSaveCsv"
            text: "Save as CSV…"
            enabled: SongUsageReport.songs.length > 0 && !SongUsageReport.saving
            onClicked: {
                // Applies a date that is still being typed, so the file has the range on screen.
                if (!SongUsageReport.setRange(fromField.text, toField.text))
                    return
                csvDialog.selectedFile = csvDialog.currentFolder + "/" + encodeURIComponent(SongUsageReport.suggestedFileName())
                csvDialog.open()
            }
        }
        Label {
            objectName: "songUsageSaved"
            Layout.fillWidth: true
            text: SongUsageReport.saved
            textFormat: Text.PlainText
            font: Theme.fontCaption
            color: Theme.textSecondary
            elide: Text.ElideMiddle
        }
        VButton {
            text: "Done"
            variant: "primary"
            onClicked: dialog.close()
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The library's songs, filtered by the sidebar's filter, plus ways to get songs in.
ColumnLayout {
    id: pane
    spacing: Theme.sm

    // A song is being dragged. The sidebar then keeps this pane shown beneath the service
    // (#263), because hiding the pane would cancel the drag.
    property bool dragging: false

    // The operator clicked a song, even the one already selected.
    signal songPicked()
    // The operator pressed Delete on a song and confirmed it (#557).
    signal songDeleteAccepted(string songId)
    // The operator made a song with New song…, which selected it.
    signal songCreated(string songId)
    // A song's Export… (#430).
    signal exportRequested(string songId, string title)
    signal slidesExportRequested(string songId, string title)   // Export Slides as Images… (#606)
    signal printRequested(string songId, string title)   // a song's Print… (#432)

    function newSong() {
        pasteDialog.open()
    }

    // How many songs the library has, and how many of them the filter shows (#409).
    Label {
        objectName: "songCount"
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.topMargin: Theme.xs
        visible: text !== ""
        text: SongLibrary.countText
        elide: Text.ElideRight
        font: Theme.fontCaption
        color: Theme.textSecondary
    }

    ListView {
        id: list
        objectName: "songList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: SongLibrary.songs
        ScrollBar.vertical: VScrollBar {}

        delegate: SongRow {
            id: row
            objectName: "librarySong" + row.index
            width: list.width
            selected: row.modelData.id === SongLibrary.selectedId
            pressedLook: dragged.down

            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                key: "song:" + row.modelData.id
                enabled: row.selected   // opening a search result selects another song
                onRequested: deleteDialog.ask(row.modelData.id, row.modelData.title)
            }

            // A click picks the song. A drag adds it to the service on drop (#263) and doesn't
            // pick it.
            SongDrag {
                id: dragged
                anchors.fill: parent
                songId: row.modelData.id
                songTitle: row.modelData.title
                onDraggingChanged: pane.dragging = dragging
                // A reload mid-drag rebuilds the row, and its drag then ends without a change.
                Component.onDestruction: if (dragging) pane.dragging = false
                onClicked: {
                    pane.forceActiveFocus()   // out of the search field, so keys drive slides again
                    SongLibrary.select(row.modelData.id)
                    ServiceList.showLibrarySong()
                    pane.songPicked()
                    DeleteKey.pick(deleteTarget)
                }
            }

            // The row's menu (#263). Opening it doesn't pick the song or take it live.
            MenuTarget {
                anchors.fill: parent
                key: "song:" + row.modelData.id
                markInset: 1
                markSideInset: Theme.sm
                menuFor: () => {
                    pane.forceActiveFocus()
                    rowMenu.songId = row.modelData.id
                    rowMenu.songTitle = row.modelData.title
                    return rowMenu
                }
            }
        }

        // This is behind the rows, so it covers only the empty space.
        MenuTarget {
            parent: list
            anchors.fill: parent
            z: -1
            key: "space:songs"
            menuFor: () => {
                pane.forceActiveFocus()
                return spaceMenu
            }
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Theme.xl)
            visible: list.count === 0
            spacing: Theme.xs + 2

            VIcon {
                Layout.alignment: Qt.AlignHCenter
                name: SongLibrary.search !== "" ? "search" : "music"
                size: 22
                color: Theme.textTertiary
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font: Theme.fontCaption
                color: Theme.textSecondary
                text: SongLibrary.search !== "" ? "No songs match."
                                                : "No songs yet. Paste lyrics or import from ProPresenter."
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: reportLine.visible ? 0 : Theme.sm
        spacing: Theme.xs + 2

        VButton {
            Layout.fillWidth: true
            text: "New song…"
            iconName: "plus"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            onClicked: pane.newSong()
        }
        VButton {
            id: importButton
            objectName: "songImportButton"
            Layout.fillWidth: true
            text: "Import…"
            iconName: "folder"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === "" && !SongLibrary.importing
            onClicked: importMenu.popup(importButton, 0, importButton.height + 2)
        }
    }

    // A summary only: an import can report hundreds of lines, and the pane is narrow. The
    // full report is behind Details.
    ReportLine {
        id: reportLine
        name: "libraryReport"
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
        text: SongLibrary.importing ? SongLibrary.importProgress : SongLibrary.reportSummary
        maximumLineCount: 10   // long lines wrap; this keeps even those bounded
        details: !SongLibrary.importing && SongLibrary.report !== SongLibrary.reportSummary ? SongLibrary.report : ""
        closable: !SongLibrary.importing
        onClosed: SongLibrary.clearReport()
    }

    component ImportMenu: VMenu {
        title: "Import"
        enabled: SongLibrary.error === "" && !SongLibrary.importing
        minimumWidth: 240

        VMenuItem { text: "ProPresenter songs (folder of .pro files)…"; onTriggered: proDialog.open() }
        VMenuItem { text: "Visualis song exports (folder)…"; onTriggered: jsonDialog.open() }
    }
    ImportMenu {
        id: importMenu
        objectName: "songImportMenu"
    }
    VMenu {
        id: spaceMenu
        objectName: "songSpaceMenu"

        VMenuItem {
            objectName: "spaceNewSong"
            text: "New song…"
            shortcutText: "\u21E7\u2318N"
            enabled: SongLibrary.error === ""
            onTriggered: pane.newSong()
        }
        ImportMenu {}
    }

    ServiceMenu {
        id: rowMenu
        objectName: "songRowMenu"
        property string songId: ""
        property string songTitle: ""
        VMenuItem {
            objectName: "addSongToServiceMenu"
            text: rowMenu.addToServiceText
            enabled: rowMenu.serviceId !== ""
            onTriggered: ServiceList.addSong(rowMenu.songId, -1)
        }
        VMenuItem {
            objectName: "printSong"
            text: "Print…"
            onTriggered: pane.printRequested(rowMenu.songId, rowMenu.songTitle)
        }
        VMenuItem {
            objectName: "exportSong"
            text: "Export…"
            enabled: !LibraryExporter.running
            onTriggered: pane.exportRequested(rowMenu.songId, rowMenu.songTitle)
        }
        VMenuItem {
            objectName: "exportSongSlides"
            text: "Export Slides as Images…"
            enabled: !SlideExporter.running
            onTriggered: pane.slidesExportRequested(rowMenu.songId, rowMenu.songTitle)
        }
    }

    FolderDialog {
        id: proDialog
        title: "Choose the folder with your ProPresenter songs"
        onAccepted: SongLibrary.importProPresenter(selectedFolder)
    }

    FolderDialog {
        id: jsonDialog
        title: "Choose a folder of Visualis song exports"
        onAccepted: SongLibrary.importSongs(selectedFolder)
    }

    SongDeleteDialog {
        id: deleteDialog
        objectName: "librarySongDeleteDialog"
        onAccepted: pane.songDeleteAccepted(songId)
    }

    PasteSongDialog {
        id: pasteDialog
        objectName: "libraryPasteDialog"
        onCreated: songId => pane.songCreated(songId)
    }
}

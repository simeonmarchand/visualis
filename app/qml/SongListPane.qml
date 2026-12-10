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

    readonly property bool dialogOpen: pasteDialog.visible || reportDialog.visible
    // A song is being dragged: the sidebar keeps the pane shown under the service it's dragged
    // to (#263), since hiding the pane would cancel the drag.
    property bool dragging: false

    // The operator clicked a song, even the one already selected.
    signal songPicked()

    component DarkMenuItem: MenuItem {
        id: menuItem
        implicitWidth: 230
        implicitHeight: 28
        leftPadding: Theme.sm + 2
        rightPadding: Theme.sm + 2
        topPadding: 0
        bottomPadding: 0
        font: Theme.fontBody
        opacity: enabled ? 1.0 : 0.45

        contentItem: Text {
            text: menuItem.text
            font: menuItem.font
            color: menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: menuItem.highlighted ? Theme.bgSurfaceHover : "transparent"
        }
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

        delegate: ItemDelegate {
            id: row
            required property var modelData
            required property int index
            objectName: "librarySong" + index
            readonly property bool isSelected: modelData.id === SongLibrary.selectedId

            width: list.width
            height: 31
            padding: 0
            hoverEnabled: true
            highlighted: isSelected
            // Doesn't take focus, so keys keep reaching the operator controls (#24).
            focusPolicy: Qt.NoFocus

            onClicked: {
                pane.forceActiveFocus()   // out of the search field, so keys drive slides again
                SongLibrary.select(row.modelData.id)
                ServiceList.showLibrarySong()
                pane.songPicked()
            }

            // Dragged into the service (#263). Once the drag starts it holds the pointer, so the
            // press is no longer a click: the song isn't picked.
            DragHandler {
                id: dragHandler
                target: null
                acceptedButtons: Qt.LeftButton
                onActiveChanged: {
                    if (active) {
                        dragged.Drag.hotSpot = centroid.pressPosition
                        dragged.Drag.active = true
                    } else {
                        dragged.Drag.drop()
                    }
                    pane.dragging = active
                }
            }

            SongDrag {
                id: dragged
                songId: row.modelData.id
                songTitle: row.modelData.title
                width: row.width
                height: row.height
                // Above the panes while it moves, so the list's clip doesn't hide it. It stays
                // until the drop is done, so the drop happens where the pointer let go.
                states: State {
                    when: dragged.Drag.active
                    ParentChange {
                        target: dragged
                        parent: row.Window.contentItem
                    }
                    PropertyChanges {
                        dragged.x: dragHandler.centroid.scenePosition.x - dragged.Drag.hotSpot.x
                        dragged.y: dragHandler.centroid.scenePosition.y - dragged.Drag.hotSpot.y
                    }
                }
            }

            // The row's menu (#263); it neither picks the song nor takes it live.
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: {
                    pane.forceActiveFocus()
                    rowMenu.songId = row.modelData.id
                    rowMenu.popup()
                }
            }

            contentItem: RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.md + 4
                anchors.rightMargin: Theme.md + 4
                spacing: Theme.sm

                VIcon {
                    name: "music"
                    size: 14
                    color: row.isSelected ? Theme.accent : (row.hovered ? Theme.textSecondary : Theme.textTertiary)
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    Layout.fillWidth: true
                    text: row.modelData.title
                    font: row.isSelected ? Theme.fontBodyMedium : Theme.fontBody
                    color: row.isSelected || row.hovered ? Theme.textPrimary : Theme.textSecondary
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
            }

            background: Item {
                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.sm
                    anchors.rightMargin: Theme.sm
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.radiusSm
                    color: row.isSelected ? Theme.accentMuted
                         : (row.down ? Theme.bgSurfacePressed
                         : (row.hovered ? Theme.bgSurfaceHover : "transparent"))

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }
                }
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
        Layout.bottomMargin: reportBox.visible ? 0 : Theme.sm
        spacing: Theme.xs + 2

        VButton {
            Layout.fillWidth: true
            text: "New song…"
            iconName: "plus"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            onClicked: pasteDialog.open()
        }
        VButton {
            id: importButton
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
    ColumnLayout {
        id: reportBox
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
        spacing: Theme.xs
        visible: reportLabel.text !== ""

        Label {
            id: reportLabel
            objectName: "libraryReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: SongLibrary.importing ? SongLibrary.importProgress : SongLibrary.reportSummary
            wrapMode: Text.WordWrap
            maximumLineCount: 10   // long lines wrap; this keeps even those bounded
            elide: Text.ElideRight
            font: Theme.fontCaption
            color: Theme.textSecondary
        }

        VButton {
            objectName: "libraryReportDetails"
            text: "Details…"
            variant: "ghost"
            compact: true
            focusPolicy: Qt.NoFocus
            visible: !SongLibrary.importing && SongLibrary.report !== SongLibrary.reportSummary
            onClicked: reportDialog.open()
        }
    }

    ImportReportDialog {
        id: reportDialog
        objectName: "libraryReportDialog"
    }

    Menu {
        id: importMenu
        padding: Theme.xs

        background: Rectangle {
            implicitWidth: 240
            radius: Theme.radiusMd
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }

        DarkMenuItem { text: "ProPresenter songs (folder of .pro files)…"; onTriggered: proDialog.open() }
        DarkMenuItem { text: "Visualis song exports (folder)…"; onTriggered: jsonDialog.open() }
    }

    ServiceMenu {
        id: rowMenu
        objectName: "songRowMenu"
        property string songId: ""
        DarkMenuItem {
            objectName: "addSongToServiceMenu"
            text: rowMenu.serviceId !== "" ? "Add to service" : "Add to service (open a service first)"
            enabled: rowMenu.serviceId !== ""
            onTriggered: ServiceList.addSong(rowMenu.songId, -1)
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

    PasteSongDialog {
        id: pasteDialog
        objectName: "libraryPasteDialog"
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The library's images and videos (#97): a thumbnail grid, filtered by the sidebar's
// filter, with import and delete. Drag a tile into the service, or right-click it to add it there (#99).
// Clicking a tile in Show mode puts it on the background layer (#164). The live tile has an
// orange border and the selected tile has a blue border.
//
// The button at the top opens a media playlist (#419). The grid then shows that playlist's files in
// the playlist's order. Dragging a tile onto another tile moves the file to that place.
ColumnLayout {
    id: pane
    spacing: Theme.sm

    // Show mode: a click puts the file on the background layer at once (#164). In the other
    // modes it only selects.
    property bool clicksGoLive: false
    property string selectedId: ""
    // A tile is being dragged. The sidebar then keeps this pane shown beneath the service
    // (#263), because hiding the pane would cancel the drag.
    property bool dragging: false
    // False while the pane is shown only because one of its tiles is being dragged over another page.
    // The pane's tiles then accept no drops.
    property bool onTop: true

    property alias playlistId: playlistBar.playlistId   // "" for All Media
    readonly property bool inPlaylist: playlistId !== ""
    readonly property list<string> playlistMedia: MediaPlaylists.revision >= 0 && MediaLibrary.revision >= 0
                                                  ? MediaPlaylists.mediaIn(playlistId) : []
    // The filter hides some of a playlist's files, so the position a move refers to is ambiguous.
    readonly property bool canReorder: inPlaylist && MediaLibrary.search === ""

    function moveInPlaylist(asset: string, to: int) {
        MediaPlaylists.moveMedia(playlistId, asset, to)
    }

    function importFiles(urls: list<url>) {
        if (inPlaylist)
            MediaPlaylists.importFiles(playlistId, urls)
        else
            MediaLibrary.importFiles(urls)
    }

    // What the Delete key does to a tile. In a playlist it only removes the file from the playlist.
    function removeTile(file: var) {
        if (inPlaylist)
            MediaPlaylists.removeMedia(playlistId, file.id)
        else
            deleteDialog.ask(file.id, file.name)
    }

    MediaPlaylistBar {
        id: playlistBar
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        enabled: SongLibrary.error === ""
        // Moves focus out of the filter. Otherwise focus returns to the filter when the menu closes, and
        // the keys stop controlling the output.
        onPressed: pane.forceActiveFocus()
    }

    GridView {
        id: grid
        objectName: "mediaGrid"
        readonly property var files: !pane.inPlaylist ? MediaLibrary.assets
            : MediaLibrary.revision >= 0 ? MediaLibrary.assetsIn(pane.playlistMedia, MediaLibrary.search) : []
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: Theme.xs
        Layout.rightMargin: Theme.xs
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.max(80, Math.floor(width / 2))
        cellHeight: Math.round((cellWidth - Theme.sm) * 9 / 16) + 30
        // A new model scrolls the grid to the top, which is correct when the grid shows another list. After
        // an edit to the current list, such as moving a file, the grid returns to its previous position.
        property string shownList: ""
        function showFiles() {
            const list = pane.playlistId + "\n" + MediaLibrary.search
            const y = list === shownList ? contentY : 0
            shownList = list
            model = files
            forceLayout()
            contentY = Math.max(0, Math.min(y, contentHeight - height))
        }
        onFilesChanged: showFiles()
        Component.onCompleted: showFiles()
        ScrollBar.vertical: VScrollBar {}

        delegate: LibraryTile {
            id: tile
            required property var modelData
            required property int index
            objectName: "mediaTile" + index
            readonly property bool isSelected: modelData.id === pane.selectedId
            readonly property bool isLive: modelData.id === LiveState.backgroundId && !LiveState.backgroundCleared
            width: grid.cellWidth
            height: grid.cellHeight
            thumbnail: modelData.thumbnail
            caption: modelData.name
            details: modelData.details
            highlight: isLive ? Theme.live : isSelected ? Theme.accent : "transparent"
            overlays: Rectangle {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.xs
                visible: tile.modelData.kind === "video"
                width: 20
                height: 16
                radius: Theme.radiusSm
                color: Theme.scrim
                border.width: 1
                border.color: Theme.borderDefault

                VIcon {
                    anchors.centerIn: parent
                    name: "video"
                    size: 10
                    color: Theme.textPrimary
                }
            }

            // Drags the tile into the service (#99). A drag that has started doesn't count as a
            // click, so dropping media on the service never takes it live.
            MediaDrag {
                id: dragged
                anchors.fill: parent
                assetId: tile.modelData.id
                mediaTitle: pane.titleOf(tile.modelData.name)
                thumbnail: tile.modelData.thumbnail
                kind: tile.modelData.kind
                ghostWidth: tile.frame.width
                ghostHeight: tile.frame.height
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onDraggingChanged: pane.dragging = dragging
                // A reload mid-drag rebuilds the row, and its drag then ends without a change.
                Component.onDestruction: if (dragging) pane.dragging = false
                onPressed: pane.forceActiveFocus()
                onClicked: mouse => {
                    if (mouse.button !== Qt.RightButton) {
                        pane.selectedId = tile.modelData.id
                        DeleteKey.pick(deleteTarget)
                        if (pane.clicksGoLive)
                            LiveState.pickBackground(tile.modelData.id)
                        return
                    }
                    tileMenu.popupFor(tile.modelData, dragged.mediaTitle, tile.index)
                }
            }
            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                // The key includes the playlist, so a click in one list never counts in another.
                key: pane.inPlaylist ? "playlistMedia:" + pane.playlistId + ":" + tile.modelData.id
                                     : "media:" + tile.modelData.id
                onRequested: pane.removeTile(tile.modelData)
            }
            // Accepts another tile of the open playlist and moves its file to this tile's place (#419).
            DropArea {
                id: reorderDrop
                objectName: "playlistReorderDrop"
                property int from: -1   // the dragged tile's place
                anchors.fill: parent
                enabled: pane.canReorder && pane.onTop
                keys: ["application/x-visualis-library-item"]   // LibraryDrag's
                onEntered: drag => {
                    const media = drag.source as MediaDrag
                    from = media ? grid.files.findIndex(f => f.id === media.assetId) : -1
                    drag.accepted = from >= 0 && from !== tile.index
                }
                onDropped: drop => {
                    // The move rebuilds the grid, so it waits until the drag has ended.
                    Qt.callLater(pane.moveInPlaylist, (drop.source as MediaDrag).assetId, tile.index)
                    drop.accept()
                }

                Rectangle {
                    objectName: "playlistDropLine"
                    visible: reorderDrop.containsDrag
                    // A file moved later goes after this one, and a file moved earlier goes before it.
                    x: reorderDrop.from < tile.index ? parent.width - width : 0
                    width: 3
                    height: parent.height
                    radius: width / 2
                    color: Theme.accent
                }
            }
        }

        LibraryEmptyState {
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Theme.xl)
            visible: grid.count === 0
            searching: MediaLibrary.search !== "" && (!pane.inPlaylist || pane.playlistMedia.length > 0)
            emptyText: pane.inPlaylist
                ? "This playlist is empty. Import files here, or right-click a file in All Media and choose Add to Playlist."
                : "No media yet. Import images or videos."
            noMatchText: "No media matches."
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: reportBox.visible ? 0 : Theme.sm
        spacing: Theme.xs + 2

        VButton {
            id: importButton
            objectName: "mediaImportButton"
            Layout.fillWidth: true
            text: "Import…"
            iconName: "plus"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === "" && !MediaLibrary.importing
            onClicked: importMenu.popup(importButton, 0, importButton.height + 2)
        }
        VButton {
            text: "Stop"
            iconName: "x"
            variant: "danger"
            compact: true
            focusPolicy: Qt.NoFocus
            visible: MediaLibrary.importing
            onClicked: MediaLibrary.stopImport()
        }
    }

    ColumnLayout {
        id: reportBox
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
        spacing: Theme.xs
        visible: reportLabel.text !== "" || playlistReport.text !== ""

        Label {
            id: playlistReport
            objectName: "mediaPlaylistReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: MediaPlaylists.report
            wrapMode: Text.WordWrap
            font: Theme.fontCaption
            color: Theme.danger
        }

        Label {
            id: reportLabel
            objectName: "mediaReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: MediaLibrary.importing ? MediaLibrary.importProgress : MediaLibrary.reportSummary
            wrapMode: Text.WordWrap
            maximumLineCount: 10
            elide: Text.ElideRight
            font: Theme.fontCaption
            color: Theme.textSecondary
        }

        VButton {
            text: "Details…"
            variant: "ghost"
            compact: true
            focusPolicy: Qt.NoFocus
            visible: !MediaLibrary.importing && MediaLibrary.report !== MediaLibrary.reportSummary
            onClicked: reportDialog.open()
        }
    }

    ImportReportDialog {
        id: reportDialog
        report: MediaLibrary.report
    }

    VMenu {
        id: importMenu
        objectName: "mediaImportMenu"
        minimumWidth: 200

        VMenuItem { text: "Images and videos…"; onTriggered: filesDialog.open() }
        VMenuItem { text: "Folder…"; onTriggered: folderDialog.open() }
    }

    // A media item's title: the file's name without its extension.
    function titleOf(name: string): string {
        return name.replace(/\.[^.]*$/, "")
    }

    MediaTileMenu {
        id: tileMenu
        inPlaylist: pane.inPlaylist
        canReorder: pane.canReorder
        lastPlace: grid.count - 1
        onNewPlaylistRequested: playlistBar.askNew([assetId])
        onMoveRequested: to => pane.moveInPlaylist(assetId, to)
        onRemoveRequested: pane.removeTile(file)
        onDeleteRequested: deleteDialog.ask(assetId, file.name)
    }

    FileDialog {
        id: filesDialog
        title: "Choose images and videos to import"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Images and videos (*.jpg *.jpeg *.png *.heic *.heif *.tif *.tiff *.bmp *.gif *.webp *.mp4 *.mov *.m4v)"]
        onAccepted: pane.importFiles(selectedFiles)
    }

    FolderDialog {
        id: folderDialog
        objectName: "mediaFolderDialog"
        title: "Choose a folder of images and videos"
        onAccepted: pane.importFiles([selectedFolder])
    }

    MediaDeleteDialog {
        id: deleteDialog
    }
}

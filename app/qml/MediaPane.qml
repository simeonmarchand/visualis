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
// The button at the top opens a media playlist (#419). The grid then shows that playlist's files in its
// order, and dragging a tile onto another moves it there.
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
    // Its tiles then take no drops.
    property bool onTop: true

    property alias playlistId: playlistBar.playlistId   // "" for All Media
    readonly property list<string> playlistMedia: MediaPlaylists.revision >= 0 ? MediaPlaylists.mediaIn(playlistId) : []
    // The filter hides some of a playlist's files, so there's no telling which place a move means.
    readonly property bool canReorder: playlistId !== "" && MediaLibrary.search === ""

    function moveInPlaylist(asset: string, to: int) {
        MediaPlaylists.moveMedia(playlistId, asset, to)
    }

    function importFiles(urls: list<url>) {
        if (playlistId === "")
            MediaLibrary.importFiles(urls)
        else
            MediaPlaylists.importFiles(playlistId, urls)
    }

    MediaPlaylistBar {
        id: playlistBar
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        enabled: SongLibrary.error === ""
        // Out of the filter, or focus goes back to it when the menu closes and the keys stop driving
        // the output.
        onPressed: pane.forceActiveFocus()
    }

    GridView {
        id: grid
        objectName: "mediaGrid"
        // The search and the files both signal assetsChanged, so reading the search follows both.
        readonly property var files: pane.playlistId === "" ? MediaLibrary.assets
            : MediaLibrary.search.length >= 0 ? MediaLibrary.assetsIn(pane.playlistMedia) : []
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: Theme.xs
        Layout.rightMargin: Theme.xs
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.max(80, Math.floor(width / 2))
        cellHeight: Math.round((cellWidth - Theme.sm) * 9 / 16) + 30
        // A new model scrolls the grid to the top. That's right for another list, but after an edit to the
        // list it shows, such as moving a file, the grid goes back to where it was.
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
                    tileMenu.assetId = tile.modelData.id
                    tileMenu.mediaTitle = dragged.mediaTitle
                    tileMenu.isVideo = tile.modelData.kind === "video"
                    tileMenu.playOnce = tile.modelData.atEnd === "hold"
                    tileMenu.scaling = tile.modelData.scaling
                    tileMenu.assetName = tile.modelData.name
                    tileMenu.place = tile.index
                    addToPlaylist.listFor(tile.modelData.id)
                    tileMenu.popup()
                }
            }
            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                // The key names the playlist too, so a click in one list never counts in another.
                key: pane.playlistId === "" ? "media:" + tile.modelData.id
                                            : "playlistMedia:" + pane.playlistId + ":" + tile.modelData.id
                onRequested: {
                    if (pane.playlistId === "")
                        deleteDialog.ask(tile.modelData.id, tile.modelData.name)
                    else
                        MediaPlaylists.removeMedia(pane.playlistId, tile.modelData.id)
                }
            }
            // Takes another tile of the open playlist, to put it in this tile's place (#419).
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
            searching: MediaLibrary.search !== "" && (pane.playlistId === "" || pane.playlistMedia.length > 0)
            emptyText: pane.playlistId === "" ? "No media yet. Import images or videos."
                : "This playlist is empty. Import files here, or right-click a file in All Media and choose Add to Playlist."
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

    ServiceMenu {
        id: tileMenu
        objectName: "mediaTileMenu"
        property string assetId: ""
        property string assetName: ""    // the file's name
        property string mediaTitle: ""   // without its extension
        property bool isVideo: false
        property bool playOnce: false
        property string scaling: "default"
        property int place: -1           // the tile's place in the grid
        readonly property bool inPlaylist: pane.playlistId !== ""
        // On a video's menu, every item reserves space for the Play Once checkmark, so the labels
        // line up. The delegate is the Scaling submenu's item.
        delegate: VMenuItem { inChoiceList: tileMenu.isVideo }
        VMenuItem {
            objectName: "addMediaToService"
            inChoiceList: tileMenu.isVideo
            text: tileMenu.addToServiceText
            enabled: tileMenu.serviceId !== ""
            onTriggered: ServiceList.addMedia(tileMenu.serviceId, tileMenu.assetId, tileMenu.mediaTitle, -1)
        }
        AddToPlaylistMenu {
            id: addToPlaylist
            objectName: "addToPlaylistMenu"
            onNewPlaylistRequested: playlistBar.askNew([assetId], false)
        }
        // A video background loops unless it's set to play once and hold its last frame (#495).
        VMenuItem {
            objectName: "mediaPlayOnce"
            text: "Play Once"
            visible: tileMenu.isVideo
            height: visible ? implicitHeight : 0   // no gap in an image's menu
            inChoiceList: true
            chosen: tileMenu.playOnce
            onTriggered: MediaLibrary.setAtEnd(tileMenu.assetId, tileMenu.playOnce ? "loop" : "hold")
        }
        // How the file is sized to the output (#420). The Default item says what it does for this file now.
        VMenu {
            id: scalingMenu
            objectName: "mediaScaling"
            title: "Scaling"
            minimumWidth: 160
            readonly property bool defaultFits: BackgroundPlayer.fillMode !== ""
                                                && BackgroundPlayer.fitsAsset("default", tileMenu.isVideo ? "video" : "image")

            Repeater {
                model: [{ value: "default", text: scalingMenu.defaultFits ? "Default (Fit)" : "Default (Fill)" },
                        { value: "fill", text: "Fill" },
                        { value: "fit", text: "Fit" }]
                delegate: VMenuItem {
                    required property var modelData
                    objectName: "mediaScaling_" + modelData.value
                    text: modelData.text
                    inChoiceList: true
                    chosen: tileMenu.scaling === modelData.value
                    onTriggered: MediaLibrary.setScaling(tileMenu.assetId, modelData.value)
                }
            }
        }
        VMenuItem {
            objectName: "moveMediaEarlier"
            text: "Move Earlier"
            visible: tileMenu.inPlaylist
            height: visible ? implicitHeight : 0
            inChoiceList: tileMenu.isVideo
            enabled: pane.canReorder && tileMenu.place > 0
            onTriggered: pane.moveInPlaylist(tileMenu.assetId, tileMenu.place - 1)
        }
        VMenuItem {
            objectName: "moveMediaLater"
            text: "Move Later"
            visible: tileMenu.inPlaylist
            height: visible ? implicitHeight : 0
            inChoiceList: tileMenu.isVideo
            enabled: pane.canReorder && tileMenu.place < grid.count - 1
            onTriggered: pane.moveInPlaylist(tileMenu.assetId, tileMenu.place + 1)
        }
        VMenuItem {
            objectName: "removeFromPlaylist"
            text: "Remove from Playlist"
            shortcutText: "\u232B"
            visible: tileMenu.inPlaylist
            height: visible ? implicitHeight : 0
            inChoiceList: tileMenu.isVideo
            onTriggered: MediaPlaylists.removeMedia(pane.playlistId, tileMenu.assetId)
        }
        VMenuItem {
            text: "Delete…"
            shortcutText: tileMenu.inPlaylist ? "" : "\u232B"   // the key's action in this list
            inChoiceList: tileMenu.isVideo
            onTriggered: deleteDialog.ask(tileMenu.assetId, tileMenu.assetName)
        }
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

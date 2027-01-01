pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Shows the library's images and videos (#97) in a grid or a list (#575), filtered by the sidebar's
// filter, with import and delete. Drag a tile into the service, or right-click it to add it there (#99).
// Clicking a tile in Show mode puts it on the background layer (#164). The live tile has an
// orange border, which is grey while black or the logo is on. The selected tile has a blue border.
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
    // The playlist's stills, including those the filter hides (#574).
    // `revision` covers a new length, which leaves playlistMedia the same.
    readonly property var playlistStills: MediaLibrary.revision >= 0
                                          ? MediaLibrary.assetsIn(playlistMedia, "").filter(f => f.kind === "image") : []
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
        hasStills: pane.playlistStills.length > 0
        onStillLengthRequested: {
            const count = pane.playlistStills.length
            stillLengthDialog.openFor(pane.playlistStills, (count === 1 ? "1 still" : count + " stills") + " in \"" + playlistName + "\"")
        }
        // Moves focus out of the filter. Otherwise focus returns to the filter when the menu closes, and
        // the keys stop controlling the output.
        onPressed: pane.forceActiveFocus()
    }

    RowLayout {
        objectName: "mediaViewControls"
        Layout.alignment: Qt.AlignRight
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        spacing: Theme.sm

        ThumbnailSizeControl {
            id: sizeControl
            // The sizes at which the grid has one more column and one fewer column.
            readonly property int forMoreColumns: Math.floor(grid.width / (grid.columns + 1))
            readonly property int forFewerColumns: Math.floor(grid.width / grid.columns) + 1
            namePrefix: "media"
            visible: !grid.listView
            from: MediaPaneSettings.minTileWidth
            // Any size above the one that gives one column would look the same.
            to: Math.max(from, Math.min(MediaPaneSettings.maxTileWidth, Math.floor(grid.width / 2) + 1))
            value: MediaPaneSettings.tileWidth   // can be above `to`, if it was set in a wider pane
            smaller: forMoreColumns >= from ? forMoreColumns : value
            larger: forFewerColumns <= to ? forFewerColumns : value
            onMoved: size => grid.keepPlace(() => MediaPaneSettings.tileWidth = size)
        }
        VSegmentedControl {
            compact: true
            // Not focusable, so the keys still control the output after a click here.
            segmentFocusPolicy: Qt.NoFocus
            model: [
                { icon: "show", tooltip: "Grid", value: MediaPaneSettings.Grid, objectName: "mediaViewGrid" },
                { icon: "list", tooltip: "List", value: MediaPaneSettings.List, objectName: "mediaViewList" }
            ]
            currentIndex: model.findIndex(entry => entry.value === MediaPaneSettings.view)
            onActivated: index => grid.keepPlace(() => MediaPaneSettings.view = model[index].value)
        }
    }

    // Shows both views. The list is a grid with one column of short rows, so the two views share the
    // tiles, the scroll position and every operator action.
    GridView {
        id: grid
        objectName: "mediaGrid"
        readonly property var files: !pane.inPlaylist ? MediaLibrary.assets
            : MediaLibrary.revision >= 0 ? MediaLibrary.assetsIn(pane.playlistMedia, MediaLibrary.search) : []
        readonly property bool listView: MediaPaneSettings.view === MediaPaneSettings.List
        readonly property int columns: listView ? 1 : Math.max(1, Math.floor(width / MediaPaneSettings.tileWidth))
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: Theme.xs
        Layout.rightMargin: Theme.xs
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.max(MediaPaneSettings.minTileWidth, Math.floor(width / columns))
        cellHeight: listView ? 40 : Math.round((cellWidth - Theme.sm) * 9 / 16) + 30
        // A new model scrolls the grid to the top, which is correct when the grid shows another list. After
        // an edit to the current list, such as moving a file, the grid returns to its previous position.
        property string shownList: ""
        function showFiles() {
            const list = pane.playlistId + "\n" + MediaLibrary.search
            // Measured from originY, because the grid moves its origin when the columns change.
            const y = list === shownList ? contentY - originY : 0
            shownList = list
            model = files
            forceLayout()
            contentY = originY + Math.max(0, Math.min(y, contentHeight - height))
        }
        // Runs `change`, which can move the tiles, and keeps one file visible. That is the selected file
        // if it was visible, otherwise the file at the top.
        function keepPlace(change: var) {
            const selected = files.findIndex(f => f.id === pane.selectedId)
            const tile = itemAtIndex(selected)
            const inSight = tile !== null && tile.y + tile.height > contentY && tile.y < contentY + height
            const kept = inSight ? selected : indexAt(0, contentY + 1)
            const before = cellHeight   // it changes whenever the view or the columns do
            change()
            if (cellHeight === before)
                return
            forceLayout()
            positionViewAtIndex(kept, inSight ? GridView.Contain : GridView.Beginning)
        }
        onFilesChanged: showFiles()
        Component.onCompleted: showFiles()
        ScrollBar.vertical: VScrollBar {}

        delegate: MediaTile {
            width: grid.cellWidth
            height: grid.cellHeight
            asRow: grid.listView
            stacked: grid.columns === 1
            // Black, the logo and a test pattern stay on, so the audience wouldn't see the file yet.
            clickHint: pane.clicksGoLive && !LiveMark.covered && !TestPattern.coveredRoles.includes("audience")
                ? "Click to put it on screen" : ""
            playlistId: pane.playlistId
            isSelected: modelData.id === pane.selectedId
            acceptsMoves: pane.canReorder && pane.onTop
            onDraggingChanged: pane.dragging = dragging
            // A reload during a drag rebuilds the row. The drag then ends without a change.
            Component.onDestruction: if (dragging) pane.dragging = false
            onPressed: pane.forceActiveFocus()
            onPicked: {
                pane.selectedId = modelData.id
                if (pane.clicksGoLive)
                    LiveState.pickBackground(modelData.id, pane.playlistId)
            }
            menu: () => {
                pane.forceActiveFocus()
                return tileMenu.menuFor(modelData, index)
            }
            onRemoveRequested: pane.removeTile(modelData)
            // The move rebuilds the grid, so it waits until the drag has ended.
            onMoveRequested: (assetId, to) => Qt.callLater(pane.moveInPlaylist, assetId, to)
        }

        // Behind the rows, so this is the empty space.
        MenuTarget {
            parent: grid
            anchors.fill: parent
            z: -1
            key: "space:media"
            menu: () => {
                pane.forceActiveFocus()
                return spaceMenu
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

        ReportLine {
            id: playlistReport
            name: "mediaPlaylistReport"
            Layout.fillWidth: true
            text: MediaPlaylists.report
            color: Theme.danger
            closable: MediaPlaylists.readError === ""
            onClosed: MediaPlaylists.clearReport()
        }

        ReportLine {
            id: reportLabel
            name: "mediaReport"
            Layout.fillWidth: true
            text: MediaLibrary.importing ? MediaLibrary.importProgress : MediaLibrary.reportSummary
            maximumLineCount: 10
            details: !MediaLibrary.importing && MediaLibrary.report !== MediaLibrary.reportSummary ? MediaLibrary.report : ""
            closable: !MediaLibrary.importing
            onClosed: MediaLibrary.clearReport()
        }
    }

    component ImportMenu: VMenu {
        title: "Import"
        enabled: importButton.enabled
        minimumWidth: 200

        VMenuItem { text: "Images and videos…"; onTriggered: filesDialog.open() }
        VMenuItem { text: "Folder…"; onTriggered: folderDialog.open() }
    }
    ImportMenu {
        id: importMenu
        objectName: "mediaImportMenu"
    }
    VMenu {
        id: spaceMenu
        objectName: "mediaSpaceMenu"

        ImportMenu {}
        VMenuItem {
            objectName: "spaceNewPlaylist"
            text: "New Playlist…"
            enabled: playlistBar.enabled
            onTriggered: playlistBar.askNew([])
        }
        VMenuSeparator {}
        VMenuItem {
            text: "Smaller thumbnails"
            offered: !grid.listView
            enabled: sizeControl.smaller < sizeControl.value
            onTriggered: sizeControl.moved(sizeControl.smaller)
        }
        VMenuItem {
            text: "Larger thumbnails"
            offered: !grid.listView
            enabled: sizeControl.larger > sizeControl.value
            onTriggered: sizeControl.moved(sizeControl.larger)
        }
        VMenu {
            title: "View"
            minimumWidth: 120

            component ViewItem: VMenuItem {
                required property int view
                inChoiceList: true
                chosen: MediaPaneSettings.view === view
                onTriggered: grid.keepPlace(() => MediaPaneSettings.view = view)
            }
            ViewItem { text: "Grid"; view: MediaPaneSettings.Grid }
            ViewItem { objectName: "spaceMediaList"; text: "List"; view: MediaPaneSettings.List }
        }
    }

    MediaTileMenu {
        id: tileMenu
        inPlaylist: pane.inPlaylist
        canReorder: pane.canReorder
        lastPlace: grid.count - 1
        onNewPlaylistRequested: playlistBar.askNew([assetId])
        onMoveRequested: to => pane.moveInPlaylist(assetId, to)
        onStillLengthRequested: stillLengthDialog.openFor([file], file.title)
        onRemoveRequested: pane.removeTile(file)
        onDeleteRequested: deleteDialog.ask(assetId, file.name)
    }

    StillLengthDialog {
        id: stillLengthDialog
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

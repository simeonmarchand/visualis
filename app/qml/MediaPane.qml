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

    GridView {
        id: grid
        objectName: "mediaGrid"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: Theme.xs
        Layout.rightMargin: Theme.xs
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.max(80, Math.floor(width / 2))
        cellHeight: Math.round((cellWidth - Theme.sm) * 9 / 16) + 30
        model: MediaLibrary.assets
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
                    tileMenu.popup()
                }
            }
            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                key: "media:" + tile.modelData.id
                onRequested: deleteDialog.ask(tile.modelData.id, tile.modelData.name)
            }
        }

        LibraryEmptyState {
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Theme.xl)
            visible: grid.count === 0
            searching: MediaLibrary.search !== ""
            emptyText: "No media yet. Import images or videos."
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
        visible: reportLabel.text !== ""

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
            text: "Delete…"
            shortcutText: "\u232B"
            inChoiceList: tileMenu.isVideo
            onTriggered: deleteDialog.ask(tileMenu.assetId, tileMenu.assetName)
        }
    }

    FileDialog {
        id: filesDialog
        title: "Choose images and videos to import"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Images and videos (*.jpg *.jpeg *.png *.heic *.heif *.tif *.tiff *.bmp *.gif *.webp *.mp4 *.mov *.m4v)"]
        onAccepted: MediaLibrary.importFiles(selectedFiles)
    }

    FolderDialog {
        id: folderDialog
        title: "Choose a folder of images and videos"
        onAccepted: MediaLibrary.importFiles([selectedFolder])
    }

    MediaDeleteDialog {
        id: deleteDialog
    }
}
